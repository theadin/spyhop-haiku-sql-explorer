#pragma once

#include <string>
#include <string_view>
#include <vector>

// Quotes schema, table and column names. Names cannot be sent as SQL parameters, so they are always escaped with
// backticks (a backtick inside the name is doubled).
namespace spyhop::SqlIdentifier {

// `name`
std::string Quote(std::string_view name);

// The name as it is when it is a plain identifier (ASCII letters, digits, _ and $, not starting with a digit or $, not
// a reserved word), so generated SQL stays readable; otherwise quoted
std::string QuoteIfNeeded(std::string_view name);

// `schema`.`name`
std::string Qualified(std::string_view schema, std::string_view name);

// `a`, `b`, `c`
std::string QuoteList(const std::vector<std::string>& names);

} // namespace spyhop::SqlIdentifier
