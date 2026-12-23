#include "core/db/QueryTable.h"

#include <algorithm>
#include <charconv>

#include "core/text/Ascii.h"

namespace spyhop {

QueryTable::QueryTable(std::vector<std::string> columnNames)
	:
	fColumnNames(std::move(columnNames))
{
}


bool
QueryTable::HasColumn(std::string_view column) const
{
	return std::any_of(fColumnNames.begin(), fColumnNames.end(),
		[&](const std::string& name) { return Ascii::EqualsIgnoreCase(name, column); });
}


std::optional<std::string>
QueryTable::Value(int row, std::string_view column) const
{
	const Row& values = fRows.at(row);
	for (size_t i = 0; i < fColumnNames.size() && i < values.size(); i++) {
		if (Ascii::EqualsIgnoreCase(fColumnNames[i], column))
			return values[i];
	}
	return std::nullopt;
}


std::string
QueryTable::Text(int row, std::string_view column) const
{
	return Value(row, column).value_or(std::string());
}


std::optional<int64_t>
QueryTable::Number(int row, std::string_view column) const
{
	const std::string text = Text(row, column);
	int64_t number = 0;
	const auto result = std::from_chars(text.data(), text.data() + text.size(), number);
	return result.ec == std::errc() ? std::optional(number) : std::nullopt;
}

} // namespace spyhop
