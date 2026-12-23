#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/sql/SqlStatementSplitter.h"

// Questions about a statement that decide what the app does before or after running it. They look at the text only.
namespace spyhop::SqlStatementCheck {

// True for a SELECT, also in parentheses or behind a WITH. Everything that is not clearly a SELECT counts as "may change
// something". Text with only comments or blanks does nothing, so it counts as a SELECT.
bool IsSelectOnly(std::string_view statement);

// The statements that are not SELECT statements
std::vector<SqlStatement> FindNonSelect(const std::vector<SqlStatement>& statements);

// True when the text is exactly one statement (a delimiter behind it is fine). The server runs the content of a
// "/*! ... */" comment, which could hide another statement, so text with such a comment is refused.
bool IsSingleStatement(std::string_view sql);

// Both of the above, for SQL that is put together around text the user typed
bool IsSingleSelect(std::string_view sql);

// True when it starts with CREATE, ALTER, DROP or RENAME, so the names for autocomplete may be out of date
bool ChangesStructure(std::string_view statement);

// True for a statement that EXPLAIN can be put in front of
bool CanExplain(std::string_view statement);

} // namespace spyhop::SqlStatementCheck


namespace spyhop {

// What "Execute current" runs, and where it is in the script
struct SqlRunTarget {
	std::string sql;
	size_t start = 0;

	// The selection when there is more than blanks in it, otherwise only the statement the caret is in. Empty when there is
	// nothing to run.
	static std::optional<SqlRunTarget> Find(std::string_view script, size_t caret, size_t selectionStart,
		size_t selectionEnd);
};

} // namespace spyhop
