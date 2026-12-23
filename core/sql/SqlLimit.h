#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace spyhop::SqlLimit {

// True if the statement has a LIMIT at its top level. Such a statement decides for itself how many rows it returns, so
// the app's own row limit must not cut it short. A LIMIT inside parentheses (a subquery, a CTE) only limits that part
// and does not count, and neither does the word in a string, a comment or a `quoted name`.
bool HasTopLevelLimit(std::string_view sql);

struct Limit {
	int64_t count = 0;
	int64_t offset = 0;

	bool operator==(const Limit&) const = default;
};

// Reads the statement's top-level LIMIT when it is written with plain numbers: "LIMIT count", "LIMIT offset, count" or
// "LIMIT count OFFSET offset". Empty when there is no top-level LIMIT, more than one (a UNION whose parts are not in
// parentheses), or a value that is not a number (a parameter, a variable).
std::optional<Limit> GetTopLevelLimit(std::string_view sql);

} // namespace spyhop::SqlLimit
