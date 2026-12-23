#include "core/designer/TriggerStatement.h"

#include <algorithm>

#include "core/sql/SqlIdentifier.h"
#include "core/sql/SqlStatementSplitter.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// Goes through a statement word by word
class Reader {
public:
	explicit Reader(std::string_view text)
		:
		fText(text)
	{
	}

	// Goes behind the word when it is next
	bool
	Take(std::string_view word)
	{
		SkipSpace();
		const size_t end = fOffset + word.size();
		if (!Ascii::StartsWithIgnoreCase(fText.substr(fOffset), word)
			|| (end < fText.size() && Ascii::IsWordCharacter(fText[end]))) {
			return false;
		}
		fOffset = end;
		return true;
	}

	bool
	TakeSymbol(char symbol)
	{
		SkipSpace();
		if (fOffset == fText.size() || fText[fOffset] != symbol)
			return false;
		fOffset++;
		return true;
	}

	// One of the words, in upper case, or empty
	std::string
	TakeOneOf(const std::vector<std::string>& words)
	{
		const auto found = std::find_if(words.begin(), words.end(), [this](const std::string& word) { return Take(word); });
		return found != words.end() ? *found : "";
	}

	// A name with or without backticks, or empty
	std::string
	TakeName()
	{
		SkipSpace();
		const size_t start = fOffset;
		if (fOffset < fText.size() && fText[fOffset] == '`') {
			fOffset = SqlStatementSplitter::SkipQuoted(fText, fOffset, '`');
			const std::string_view quoted = fText.substr(start, fOffset - start);
			return quoted.size() < 3 || quoted.back() != '`' ? "" : Ascii::ReplaceAll(quoted.substr(1, quoted.size() - 2), "``", "`");
		}
		while (fOffset < fText.size() && Ascii::IsWordCharacter(fText[fOffset]))
			fOffset++;
		return std::string(fText.substr(start, fOffset - start));
	}

	// [schema.]name, without the schema
	std::string
	TakeQualifiedName()
	{
		const std::string name = TakeName();
		return !name.empty() && TakeSymbol('.') ? TakeName() : name;
	}

	// The account of a DEFINER clause: everything up to a blank outside of quotes
	void
	SkipAccount()
	{
		if (Take("CURRENT_USER")) {
			const size_t end = fOffset;
			if (!TakeSymbol('(') || !TakeSymbol(')'))
				fOffset = end;
			return;
		}
		SkipSpace();
		while (fOffset < fText.size() && !Ascii::IsSpace(fText[fOffset])) {
			const char character = fText[fOffset];
			if (character == '`' || character == '\'' || character == '"')
				fOffset = SqlStatementSplitter::SkipQuoted(fText, fOffset, character);
			else
				fOffset++;
		}
	}

	size_t Offset() const { return fOffset; }

	void
	SkipSpace()
	{
		while (fOffset < fText.size() && Ascii::IsSpace(fText[fOffset]))
			fOffset++;
	}

private:
	const std::string_view fText;
	size_t fOffset = 0;
};


std::string
Normalize(std::string_view sql)
{
	return std::string(Ascii::Trim(Ascii::ReplaceAll(Ascii::ReplaceAll(sql, "\r\n", "\n"), "\r", "\n")));
}

} // namespace


bool
TriggerHeader::HasBody() const
{
	Reader reader(rest);
	if (!reader.TakeOneOf({ "FOLLOWS", "PRECEDES" }).empty())
		reader.TakeName();
	reader.SkipSpace();
	return reader.Offset() < rest.size();
}


const std::vector<std::string>&
TriggerStatement::Timings()
{
	static const std::vector<std::string> timings = { "BEFORE", "AFTER" };
	return timings;
}


const std::vector<std::string>&
TriggerStatement::Events()
{
	static const std::vector<std::string> events = { "INSERT", "UPDATE", "DELETE" };
	return events;
}


std::optional<TriggerHeader>
TriggerStatement::Read(std::string_view sql)
{
	Reader reader(sql);
	TriggerHeader header;
	if (!reader.Take("CREATE"))
		return std::nullopt;

	// Who it runs as
	reader.SkipSpace();
	const size_t definerStart = reader.Offset();
	if (reader.Take("DEFINER")) {
		if (!reader.TakeSymbol('='))
			return std::nullopt;
		reader.SkipAccount();
		header.definer = sql.substr(definerStart, reader.Offset() - definerStart);
	}

	// The name
	if (!reader.Take("TRIGGER"))
		return std::nullopt;
	if (reader.Take("IF")) {
		if (!reader.Take("NOT") || !reader.Take("EXISTS"))
			return std::nullopt;
		header.isIfNotExists = true;
	}
	header.name = reader.TakeQualifiedName();

	// When it runs, and for which table
	header.timing = reader.TakeOneOf(Timings());
	header.event = reader.TakeOneOf(Events());
	if (header.name.empty() || header.timing.empty() || header.event.empty() || !reader.Take("ON")
		|| reader.TakeQualifiedName().empty() || !reader.Take("FOR") || !reader.Take("EACH") || !reader.Take("ROW")) {
		return std::nullopt;
	}
	header.rest = sql.substr(reader.Offset());
	return header;
}


std::string
TriggerStatement::Build(const TriggerHeader& header, const std::string& schema, const std::string& table)
{
	return "CREATE " + (header.definer.empty() ? "" : header.definer + " ") + "TRIGGER "
		+ (header.isIfNotExists ? "IF NOT EXISTS " : "") + SqlIdentifier::Qualified(schema, header.name) + " "
		+ header.timing + " " + header.event + " ON " + SqlIdentifier::Qualified(schema, table) + " FOR EACH ROW" + header.rest;
}


std::string
TriggerStatement::Template(const std::string& schema, const std::string& table, const std::string& timing,
	const std::string& event, const std::vector<std::string>& takenNames)
{
	const auto isTaken = [&](const std::string& name) {
		return std::any_of(takenNames.begin(), takenNames.end(),
			[&](const std::string& taken) { return Ascii::EqualsIgnoreCase(taken, name); });
	};
	const std::string base = table + "_" + timing + "_" + event;
	std::string name = base;
	for (int number = 1; isTaken(name); number++)
		name = base + "_" + std::to_string(number);
	return "CREATE DEFINER = CURRENT_USER TRIGGER " + SqlIdentifier::Qualified(schema, name) + " " + timing + " " + event
		+ " ON " + SqlIdentifier::Quote(table) + " FOR EACH ROW\nBEGIN\n\nEND";
}


std::string
TriggerStatement::FromServer(const std::string& schema, const std::string& name, const std::string& timing,
	const std::string& event, const std::string& table, const std::optional<std::string>& definer, const std::string& body)
{
	// A user name can have an @ in it, a host cannot
	std::string definerClause;
	const size_t at = definer ? definer->rfind('@') : std::string::npos;
	if (at != std::string::npos && at > 0) {
		definerClause = "DEFINER=" + SqlIdentifier::Quote(definer->substr(0, at)) + "@"
			+ SqlIdentifier::Quote(definer->substr(at + 1)) + " ";
	}
	return "CREATE " + definerClause + "TRIGGER " + SqlIdentifier::Qualified(schema, name) + " " + Ascii::ToUpper(timing) + " "
		+ Ascii::ToUpper(event) + " ON " + SqlIdentifier::Quote(table) + " FOR EACH ROW\n" + body;
}


bool
TriggerStatement::IsSame(std::string_view left, std::string_view right)
{
	return Normalize(left) == Normalize(right);
}

} // namespace spyhop
