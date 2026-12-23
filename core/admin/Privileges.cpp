#include "core/admin/Privileges.h"

#include <algorithm>

#include "core/sql/SqlIdentifier.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// Offset behind the quoted text that starts here. A quote inside is doubled, or follows a backslash in '...'.
size_t
SkipQuoted(std::string_view text, size_t start)
{
	const char quote = text[start];
	for (size_t i = start + 1; i < text.size(); i++) {
		if (text[i] == '\\' && quote == '\'')
			i++;
		else if (text[i] == quote) {
			if (i + 1 >= text.size() || text[i + 1] != quote)
				return i + 1;
			i++;
		}
	}
	return text.size();
}


bool
IsQuote(char character)
{
	return character == '`' || character == '"' || character == '\'';
}


// Offset of a word such as " ON " that is not inside quotes or parentheses, or npos
size_t
FindOutside(std::string_view text, std::string_view word, size_t from)
{
	int depth = 0;
	for (size_t i = from; i < text.size();) {
		if (depth == 0 && Ascii::StartsWithIgnoreCase(text.substr(i), word))
			return i;
		if (IsQuote(text[i])) {
			i = SkipQuoted(text, i);
			continue;
		}
		depth += text[i] == '(' ? 1 : text[i] == ')' ? -1 : 0;
		i++;
	}
	return std::string_view::npos;
}


// The schema pattern of "`name`.*", or empty for something else. The quotes depend on the server's settings.
std::optional<std::string>
ReadSchemaScope(std::string_view text)
{
	if (!text.ends_with(".*"))
		return std::nullopt;
	std::string_view name = text.substr(0, text.size() - 2);
	if (name.empty())
		return std::nullopt;
	if (!IsQuote(name.front())) {
		// "TABLE x.y" and "PROCEDURE x.y" are other kinds of grants
		const bool isPlain = std::none_of(name.begin(), name.end(), [](char c) { return Ascii::IsSpace(c) || c == '.'; });
		return isPlain ? std::optional<std::string>(name) : std::nullopt;
	}
	if (SkipQuoted(name, 0) != name.size() || name.size() < 2)
		return std::nullopt;
	const std::string quote(1, name.front());
	return Ascii::ReplaceAll(name.substr(1, name.size() - 2), quote + quote, quote);
}

} // namespace


// #pragma mark - GrantScope


std::string
GrantScope::PatternFor(std::string_view schema)
{
	std::string pattern;
	for (const char character : schema) {
		if (character == '_' || character == '%' || character == '\\')
			pattern += '\\';
		pattern += character;
	}
	return pattern;
}


std::string
GrantScope::NameOf(std::string_view pattern)
{
	std::string name;
	for (size_t i = 0; i < pattern.size(); i++) {
		const bool isEscape = pattern[i] == '\\' && i + 1 < pattern.size()
			&& (pattern[i + 1] == '_' || pattern[i + 1] == '%' || pattern[i + 1] == '\\');
		name += isEscape ? pattern[++i] : pattern[i];
	}
	return name;
}


std::string
GrantScope::Quoted(const std::string& scope)
{
	return scope == kGlobal ? scope : SqlIdentifier::Quote(scope) + ".*";
}


// #pragma mark - PrivilegeCatalog


PrivilegeCatalog::PrivilegeCatalog(const QueryTable& serverList)
{
	for (int row = 0; row < serverList.RowCount(); row++) {
		std::string name = Ascii::ToUpper(serverList.Text(row, "Privilege"));

		// These are not granted like the others: USAGE means none, GRANT OPTION has its own box, and PROXY is for an account
		if (name.empty() || name == "USAGE" || name == "GRANT OPTION" || name == "PROXY")
			continue;

		// The first versions of MariaDB with it list it under another name than SHOW GRANTS
		if (name == "DELETE VERSIONING ROWS")
			name = "DELETE HISTORY";

		// The context says what it is for. EVENT is listed as one for the server only, but schemas have it too.
		const std::string context = serverList.Text(row, "Context");
		const bool isForSchemas = name == "EVENT" || Ascii::ContainsIgnoreCase(context, "Databases")
			|| Ascii::ContainsIgnoreCase(context, "Tables") || Ascii::ContainsIgnoreCase(context, "Functions");
		if (!Contains(name))
			fPrivileges.push_back({ name, isForSchemas, serverList.Text(row, "Comment") });
	}
	std::sort(fPrivileges.begin(), fPrivileges.end(),
		[](const Privilege& left, const Privilege& right) { return left.name < right.name; });
}


std::vector<Privilege>
PrivilegeCatalog::For(const std::string& scope) const
{
	std::vector<Privilege> privileges;
	std::copy_if(fPrivileges.begin(), fPrivileges.end(), std::back_inserter(privileges),
		[&](const Privilege& privilege) { return scope == GrantScope::kGlobal || privilege.isForSchemas; });
	return privileges;
}


bool
PrivilegeCatalog::Contains(std::string_view name) const
{
	return std::any_of(fPrivileges.begin(), fPrivileges.end(),
		[&](const Privilege& privilege) { return privilege.name == name; });
}


// #pragma mark - Grant


std::optional<Grant>
Grant::Parse(std::string_view line, const PrivilegeCatalog& catalog)
{
	// GRANT <privileges> ON <scope> TO <account and options>. Roles are granted without ON.
	line = Ascii::Trim(line);
	constexpr std::string_view kGrant = "GRANT ";
	if (!Ascii::StartsWithIgnoreCase(line, kGrant))
		return std::nullopt;
	const size_t on = FindOutside(line, " ON ", kGrant.size() - 1);
	if (on == std::string_view::npos)
		return std::nullopt;
	const size_t to = FindOutside(line, " TO ", on + 3);
	if (to == std::string_view::npos)
		return std::nullopt;

	// Where
	Grant grant;
	const std::string_view scope = Ascii::Trim(line.substr(on + 4, to - on - 4));
	if (scope == GrantScope::kGlobal)
		grant.scope = scope;
	else if (const std::optional<std::string> schema = ReadSchemaScope(scope))
		grant.scope = *schema;
	else
		return std::nullopt;

	// What. A comma inside parentheses belongs to a list of columns.
	std::string_view names = line.substr(kGrant.size(), on - kGrant.size());
	while (!names.empty()) {
		const size_t comma = FindOutside(names, ",", 0);
		const std::string name = Ascii::ToUpper(Ascii::Trim(names.substr(0, comma)));
		names = comma == std::string_view::npos ? std::string_view() : names.substr(comma + 1);
		if (name == "ALL" || name == "ALL PRIVILEGES") {
			for (const Privilege& privilege : catalog.For(grant.scope))
				grant.privileges.push_back(privilege.name);
		} else if (catalog.Contains(name))
			grant.privileges.push_back(name);
	}
	grant.withGrantOption = FindOutside(line, " WITH GRANT OPTION", to) != std::string_view::npos;
	return grant;
}


std::string
Grant::WithoutSecrets(std::string_view line)
{
	// IDENTIFIED BY PASSWORD '*hash', or IDENTIFIED VIA plugin USING '*hash' OR other USING '...'
	const size_t start = FindOutside(line, " IDENTIFIED ", 0);
	if (start == std::string_view::npos)
		return std::string(line);
	std::string text(line.substr(0, start));
	for (size_t i = start; i < line.size();) {
		const size_t end = IsQuote(line[i]) ? SkipQuoted(line, i) : i + 1;
		if (line[i] == '\'')
			text += "'…'";
		else
			text += line.substr(i, end - i);
		i = end;
	}
	return text;
}


// #pragma mark - PrivilegeSet


bool
PrivilegeSet::Has(std::string_view name) const
{
	return std::binary_search(names.begin(), names.end(), name);
}


void
PrivilegeSet::Set(const std::string& name, bool isGranted)
{
	const auto place = std::lower_bound(names.begin(), names.end(), name);
	const bool isThere = place != names.end() && *place == name;
	if (isGranted && !isThere)
		names.insert(place, name);
	else if (!isGranted && isThere)
		names.erase(place);
}


PrivilegeSet
PrivilegeSet::Of(const std::vector<Grant>& grants, const std::string& scope)
{
	PrivilegeSet set;
	for (const Grant& grant : grants) {
		if (grant.scope != scope)
			continue;
		for (const std::string& name : grant.privileges)
			set.Set(name, true);
		set.withGrantOption |= grant.withGrantOption;
	}
	return set;
}

} // namespace spyhop
