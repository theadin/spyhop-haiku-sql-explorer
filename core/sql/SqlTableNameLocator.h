#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace spyhop {

// A name found in SQL text that may be a table: what it says and where it is written
struct TableNameAtOffset {
	// The schema written right in front of the name ("shop" in shop.orders), if any
	std::optional<std::string> schema;
	// The name without backticks
	std::string table;
	// Where the name is written, backticks included (the schema in front is not part of it)
	size_t start = 0;
	size_t length = 0;
};

namespace SqlTableNameLocator {

// The name that the offset touches (inside it, or right before or behind it). Empty when the offset is not at a name, or
// is in a comment or a string. Whether the name really is a table is for the caller to check against the schema.
std::optional<TableNameAtOffset> Find(std::string_view text, size_t offset);

} // namespace SqlTableNameLocator

} // namespace spyhop
