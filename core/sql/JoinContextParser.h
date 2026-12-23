#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/sql/SqlTokenizer.h"

namespace spyhop {

// A table named in a statement, as it is written there
struct TableReference {
	std::optional<std::string> schema;
	std::string table;
	std::optional<std::string> alias;

	// What the query's columns are prefixed with: the alias if there is one, otherwise the table name
	const std::string& Qualifier() const { return alias ? *alias : table; }
};

// A JOIN that is waiting for its ON condition
struct JoinContext {
	// The tables before it in the same statement and at the same parenthesis level, in order of appearance
	std::vector<TableReference> earlierTables;
	// The table that was just joined
	TableReference joiningTable;
	// True when the caret touches the table name, so text to insert must start with a space
	bool needsLeadingSpace = false;
};

// Looks at the SQL typed so far and finds out whether the caret is right after "JOIN table [alias]", where an ON
// condition belongs, or right after "JOIN ", where a table belongs. Quotes, comments, subqueries and scripts with several
// statements are handled.
namespace JoinContextParser {

// The join the caret is in, or empty when the caret is somewhere else
std::optional<JoinContext> Parse(std::string_view textBeforeCaret);

// The tables in front of a JOIN when the caret is behind "JOIN " with nothing typed after it yet, or empty when the caret
// is somewhere else. Every kind of join counts, because each one is followed by a table.
std::optional<std::vector<TableReference>> ParseJoinTarget(std::string_view textBeforeCaret);

// Reads "[schema.]table [[AS] alias]" starting at position and moves position behind it. Empty, with position left
// alone, when no plain table name follows, for example for "(SELECT ...)".
std::optional<TableReference> ReadTableReference(const std::vector<SqlToken>& tokens, size_t& position);

} // namespace JoinContextParser

} // namespace spyhop
