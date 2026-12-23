#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/db/QueryTable.h"

namespace spyhop {

// One row of what EXPLAIN answers in its table format: how the server reads one table of a query
struct ExplainRow {
	std::string selectType;

	// The table or its alias; "<derived2>" and "<union1,2>" stand for temporary results
	std::optional<std::string> table;

	// const, eq_ref, ref, range, index (the whole index) or ALL (the whole table)
	std::string type;

	std::optional<std::string> possibleKeys;
	std::optional<std::string> key;

	// About how many rows are read
	std::optional<int64_t> rows;

	// "Using filesort", "Using temporary", ...
	std::string extra;
};


// The answer to EXPLAIN, or why there is none
struct ExplainPlan {
	std::optional<std::vector<ExplainRow>> rows;
	std::string error;

	// Values are found by the name of their column, because MariaDB leaves out some of those MySQL has. An answer in another
	// format, such as TREE, gives an error.
	static ExplainPlan FromTable(const QueryTable& table);
};

} // namespace spyhop
