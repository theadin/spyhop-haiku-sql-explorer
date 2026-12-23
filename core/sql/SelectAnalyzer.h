#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace spyhop {

// One entry of a SELECT list
struct SelectItem {
	enum class Kind {
		Column,			// a plain column of the table, with or without a qualifier or alias
		Star,			// "*" or "t.*": every column of the table
		Expression		// anything else
	};

	Kind kind = Kind::Expression;
	// For a column: its name in the table, without quotes
	std::string columnName;
};


// What is known about a SELECT statement
struct SelectAnalysis {
	// Why the result cannot be edited, as a short phrase such as "the query joins several tables". Empty when it can.
	std::optional<std::string> readOnlyReason;
	// The schema written in front of the table name
	std::optional<std::string> schema;
	std::string table;
	std::vector<SelectItem> items;

	bool IsEditable() const { return !readOnlyReason; }
};


namespace SelectAnalyzer {

// Decides from the text whether the rows of a SELECT can be traced back to one table, so they could be edited: one plain
// table in FROM, and none of JOIN, GROUP BY, HAVING, DISTINCT, UNION, WITH, a subquery in FROM, aggregate or window
// functions. Subqueries elsewhere are fine, because they do not change which rows come back.
SelectAnalysis Analyze(std::string_view sql);

} // namespace SelectAnalyzer

} // namespace spyhop
