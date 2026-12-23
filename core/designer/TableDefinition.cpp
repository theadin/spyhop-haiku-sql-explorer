#include "core/designer/TableDefinition.h"

#include <charconv>

#include "core/designer/TriggerStatement.h"
#include "core/sql/SqlIdentifier.h"
#include "core/sql/SqlStatementSplitter.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// Where a word is in a data type, or npos. Words inside the quoted values of an ENUM do not count.
size_t
FindWord(std::string_view type, std::string_view word)
{
	size_t offset = 0;
	while (offset < type.size()) {
		if (type[offset] == '\'' || type[offset] == '"') {
			offset = SqlStatementSplitter::SkipQuoted(type, offset, type[offset]);
			continue;
		}
		size_t end = offset;
		while (end < type.size() && Ascii::IsWordCharacter(type[end]))
			end++;
		if (Ascii::EqualsIgnoreCase(type.substr(offset, end - offset), word))
			return offset;
		offset = std::max(end, offset + 1);
	}
	return std::string_view::npos;
}


// Takes a name from the start of the text, with or without backticks. Empty when there is none.
std::string
TakeName(std::string_view& text)
{
	std::string name;
	if (!text.empty() && text.front() == '`') {
		size_t offset = 1;
		while (offset < text.size()) {
			if (text[offset] != '`') {
				name += text[offset++];
			} else if (offset + 1 < text.size() && text[offset + 1] == '`') {
				name += '`';
				offset += 2;
			} else {
				text.remove_prefix(offset + 1);
				return name;
			}
		}
		return {};
	}
	while (!text.empty() && !Ascii::IsSpace(text.front()) && std::string_view("`,()").find(text.front()) == std::string_view::npos) {
		name += text.front();
		text.remove_prefix(1);
	}
	return name;
}

} // namespace


// #pragma mark - ColumnDefinition


bool
ColumnDefinition::IsGenerated() const
{
	return !Ascii::Trim(generatedExpression).empty();
}


bool
ColumnDefinition::HasTypeWord(std::string_view word) const
{
	return FindWord(dataType, word) != std::string_view::npos;
}


void
ColumnDefinition::SetTypeWord(std::string_view word, bool isSet)
{
	const size_t offset = FindWord(dataType, word);
	if (isSet == (offset != std::string_view::npos))
		return;
	std::string type = dataType;
	if (isSet)
		type += " " + std::string(word);
	else
		type = std::string(Ascii::Trim(type.substr(0, offset))) + type.substr(offset + word.size());
	dataType = Ascii::Trim(type);
}


// #pragma mark - IndexDefinition


std::string
IndexDefinition::PartsText(const std::vector<Part>& parts)
{
	std::string text;
	for (const Part& part : parts) {
		text += (text.empty() ? "" : ", ") + SqlIdentifier::QuoteIfNeeded(part.column);
		if (part.prefixLength)
			text += "(" + std::to_string(*part.prefixLength) + ")";
		if (part.isDescending)
			text += " DESC";
	}
	return text;
}


std::optional<std::vector<IndexDefinition::Part>>
IndexDefinition::ReadParts(std::string_view text)
{
	std::vector<Part> parts;
	text = Ascii::Trim(text);
	while (!text.empty()) {
		Part part{ TakeName(text) };
		if (part.column.empty())
			return std::nullopt;
		text = Ascii::Trim(text);

		// The length
		if (text.starts_with('(')) {
			text = Ascii::Trim(text.substr(1));
			int64_t length = 0;
			const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), length);
			if (error != std::errc() || length < 1)
				return std::nullopt;
			text = Ascii::Trim(text.substr(end - text.data()));
			if (!text.starts_with(')'))
				return std::nullopt;
			text = Ascii::Trim(text.substr(1));
			part.prefixLength = length;
		}

		// The order
		const std::string order = Ascii::ToUpper(text.substr(0, text.find(',')));
		if (!Ascii::Trim(order).empty()) {
			part.isDescending = Ascii::Trim(order) == "DESC";
			if (!part.isDescending && Ascii::Trim(order) != "ASC")
				return std::nullopt;
			text.remove_prefix(order.size());
		}
		parts.push_back(std::move(part));

		// The comma before the next one
		if (text.empty())
			break;
		text = Ascii::Trim(text.substr(1));
		if (text.empty())
			return std::nullopt;
	}
	return parts;
}


// #pragma mark - ForeignKeyDefinition


const std::vector<std::string>&
ForeignKeyDefinition::Actions()
{
	static const std::vector<std::string> actions = { "RESTRICT", "CASCADE", "SET NULL", "NO ACTION", "SET DEFAULT" };
	return actions;
}


std::string
ForeignKeyDefinition::NamesText(const std::vector<std::string>& names)
{
	std::string text;
	for (const std::string& name : names)
		text += (text.empty() ? "" : ", ") + SqlIdentifier::QuoteIfNeeded(name);
	return text;
}


std::optional<std::vector<std::string>>
ForeignKeyDefinition::ReadNames(std::string_view text)
{
	const std::optional<std::vector<IndexDefinition::Part>> parts = IndexDefinition::ReadParts(text);
	if (!parts)
		return std::nullopt;
	std::vector<std::string> names;
	for (const IndexDefinition::Part& part : *parts) {
		if (part.prefixLength || part.isDescending)
			return std::nullopt;
		names.push_back(part.column);
	}
	return names;
}


// #pragma mark - TriggerDefinition


std::string
TriggerDefinition::Name() const
{
	if (const std::optional<TriggerHeader> header = TriggerStatement::Read(sql))
		return header->name;
	return originalName.value_or("(new trigger)");
}

} // namespace spyhop
