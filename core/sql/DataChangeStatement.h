#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/sql/SqlStatementSplitter.h"
#include "core/sql/SqlTokenizer.h"

namespace spyhop {

// What is known about an UPDATE or DELETE statement
struct DataChange {
	enum class Kind {
		Update,
		Delete
	};

	Kind kind = Kind::Update;

	// The schema written in front of the table name
	std::optional<std::string> schema;

	// The one table that is changed; empty when the statement names several tables
	std::optional<std::string> table;

	bool hasWhere = false;

	// The condition, without the word WHERE
	std::vector<SqlToken> whereTokens;

	// True when the WHERE compares every primary key column with a value ("id = 5", "5 = id", "id <=> 5" or "id IN (...)")
	// and has no OR at its top level, which would let other rows through. This looks at the text only, so it is a good
	// guess and not a proof.
	bool WhereCoversKey(const std::vector<std::string>& keyColumns) const;
};

// Empty when the statement is not an UPDATE or a DELETE
std::optional<DataChange> ParseDataChange(std::string_view statement);


// A statement that may change more rows than the user meant
struct RiskyStatement {
	SqlStatement statement;
	// "it has no WHERE, so it changes every row"
	std::string reason;
};

// Reads the names of a table's primary key columns; none when it has no key. It may throw.
using PrimaryKeyLookup = std::function<std::vector<std::string>(const std::string& schema, const std::string& table)>;

// The UPDATE and DELETE statements of a script that have no WHERE, or one that does not use the table's primary key. The
// default schema counts for table names without a schema.
std::vector<RiskyStatement> FindRiskyChanges(const std::vector<SqlStatement>& statements,
	const std::optional<std::string>& defaultSchema, const PrimaryKeyLookup& primaryKeyOf);

} // namespace spyhop
