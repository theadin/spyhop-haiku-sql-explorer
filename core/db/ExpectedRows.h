#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Works out how many rows a statement is expected to return, so a running query can show "N of M". Neither server sends a
// row count ahead of the rows, so this is put together from the app's row limit, a LIMIT in the statement and the table's
// row count from information_schema, which is only an estimate for InnoDB.
namespace spyhop {

struct RowExpectation {
	enum class Kind {
		Expected,	// very likely this many: "312 of 1,000"
		About,		// from the table's statistics, which can be far off: "312 of about 48,000"
		UpTo		// only a ceiling, far fewer may come: "312 of up to 1,000"
	};

	int64_t rows = 0;
	Kind kind = Kind::UpTo;

	bool operator==(const RowExpectation&) const = default;
};


namespace ExpectedRows {

// A table a statement reads all rows of
struct WholeTable {
	// Empty when the name is written without a schema
	std::optional<std::string> schema;
	std::string table;
};

// The table whose row count tells how many rows the statement returns: only for a SELECT of plain columns from one table,
// without WHERE, grouping or DISTINCT. Empty for everything else, because the size of a table then says little about the
// result. A select list with parentheses counts as "everything else", since it can hold COUNT(*).
std::optional<WholeTable> FindWholeTable(std::string_view sql);

// Combines what is known; empty when nothing is. The row limit (0 is none) does not count when the statement has its own
// LIMIT. tableRows is the row count of the table from FindWholeTable, when it is known.
std::optional<RowExpectation> Calculate(std::string_view sql, int rowLimit, std::optional<int64_t> tableRows);

} // namespace ExpectedRows

} // namespace spyhop
