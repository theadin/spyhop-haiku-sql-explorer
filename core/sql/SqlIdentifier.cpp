#include "core/sql/SqlIdentifier.h"

#include <algorithm>

#include "core/sql/SqlKeywords.h"
#include "core/text/Ascii.h"

namespace spyhop::SqlIdentifier {

std::string
Quote(std::string_view name)
{
	return "`" + Ascii::ReplaceAll(name, "`", "``") + "`";
}


std::string
QuoteIfNeeded(std::string_view name)
{
	const bool isPlain = !name.empty()
		&& (Ascii::IsLetter(name[0]) || name[0] == '_')
		&& std::all_of(name.begin(), name.end(), [](char character) {
			return Ascii::IsLetter(character) || Ascii::IsDigit(character) || character == '_' || character == '$';
		})
		&& !SqlKeywords::IsReserved(name);
	return isPlain ? std::string(name) : Quote(name);
}


std::string
Qualified(std::string_view schema, std::string_view name)
{
	return Quote(schema) + "." + Quote(name);
}


std::string
QuoteList(const std::vector<std::string>& names)
{
	std::string list;
	for (const std::string& name : names) {
		if (!list.empty())
			list += ", ";
		list += Quote(name);
	}
	return list;
}

} // namespace spyhop::SqlIdentifier
