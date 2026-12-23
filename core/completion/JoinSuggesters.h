#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/model/Metadata.h"
#include "core/sql/JoinContextParser.h"

namespace spyhop {

// Gives the cached tables and foreign keys of a schema, or null when it is not loaded
using SchemaLookup = std::function<std::shared_ptr<const SchemaObjects>(const std::string& schema)>;


// One ON condition worth offering
struct JoinConditionSuggestion {
	// For example "gaga.bubu_id = bubu.id" (without the word ON)
	std::string condition;
	// Short explanation shown next to it, for example "foreign key fk_gaga"
	std::string source;
};

// Works out the ON conditions for a JOIN from the foreign keys between the joined table and the tables before it. The
// column that holds the foreign key is written on the left.
std::vector<JoinConditionSuggestion> SuggestJoinConditions(const JoinContext& context,
	const std::optional<std::string>& defaultSchema, const SchemaLookup& lookup);


// How a table that could be joined relates to the tables already in the query
enum class JoinTableRelation {
	kReferencesEarlierTable,	// it has a foreign key that points at a table of the query
	kReferencedByEarlierTable,	// a table of the query has a foreign key that points at it
	kOther
};

// One table to offer after JOIN
struct JoinTableSuggestion {
	std::string schema;
	std::string table;
	JoinTableRelation relation = JoinTableRelation::kOther;
	// The table of the query it is linked to; empty for kOther
	std::string relatedTable;
};

// The tables to offer right after "JOIN": first the tables with a foreign key to a table of the query, then the tables
// those have foreign keys to, then every other table of the default schema. Empty when none of the earlier tables is a
// known table, because then there is nothing to base the order on.
std::vector<JoinTableSuggestion> SuggestJoinTables(const std::vector<TableReference>& earlierTables,
	const std::optional<std::string>& defaultSchema, const SchemaLookup& lookup);

} // namespace spyhop
