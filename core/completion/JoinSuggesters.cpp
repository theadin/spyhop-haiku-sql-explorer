#include "core/completion/JoinSuggesters.h"

#include <algorithm>
#include <set>
#include <utility>

#include "core/sql/SqlIdentifier.h"
#include "core/text/Ascii.h"

namespace spyhop {

using Ascii::EqualsIgnoreCase;

namespace {

// ---- Join conditions ----

// Adds a suggestion for every foreign key of "owner" that points at "target"
void
AddConditions(std::vector<JoinConditionSuggestion>& suggestions, const TableReference& owner, const std::string& ownerSchema,
	const TableReference& target, const std::string& targetSchema, const SchemaLookup& lookup)
{
	const std::shared_ptr<const SchemaObjects> objects = lookup(ownerSchema);
	if (!objects)
		return;

	const std::string ownerName = SqlIdentifier::QuoteIfNeeded(owner.Qualifier());
	const std::string targetName = SqlIdentifier::QuoteIfNeeded(target.Qualifier());
	for (const ForeignKeyLink& link : objects->foreignKeys) {
		if (!EqualsIgnoreCase(link.table, owner.table) || !EqualsIgnoreCase(link.referencedSchema, targetSchema)
			|| !EqualsIgnoreCase(link.referencedTable, target.table))
			continue;

		// One "a.x = b.y" per column pair; the pairs of a composite key are joined with AND
		std::string condition;
		const size_t pairCount = std::min(link.columns.size(), link.referencedColumns.size());
		for (size_t i = 0; i < pairCount; i++) {
			if (i > 0)
				condition += " AND ";
			condition += ownerName + "." + SqlIdentifier::QuoteIfNeeded(link.columns[i]) + " = "
				+ targetName + "." + SqlIdentifier::QuoteIfNeeded(link.referencedColumns[i]);
		}

		// The same condition can be found twice (self joins), and is offered once
		const bool isKnown = std::any_of(suggestions.begin(), suggestions.end(),
			[&](const JoinConditionSuggestion& other) { return other.condition == condition; });
		if (!isKnown)
			suggestions.push_back({ std::move(condition), "foreign key " + link.constraintName });
	}
}


// ---- Join tables ----

// A table of the query that exists in a loaded schema
struct KnownTable {
	std::string schema;
	std::string table;
	std::shared_ptr<const SchemaObjects> objects;
};

using TableKeySet = std::set<std::string, Ascii::LessIgnoreCase>;


// One text for schema and table, for the sets below
std::string
Key(const std::string& schema, const std::string& table)
{
	return schema + '\0' + table;
}


// True for a table that is already in the query but is not the table it is linked to. In a chain such as "customers JOIN
// orders JOIN", orders and customers point at each other, yet joining either again would need an alias, so they are left
// for the "other" group. A table that points at itself stays, because a self join is likely.
bool
IsOtherTableOfQuery(const TableKeySet& inQuery, const std::string& schema, const std::string& table, const KnownTable& linked)
{
	const bool isLinkedTableItself = EqualsIgnoreCase(schema, linked.schema) && EqualsIgnoreCase(table, linked.table);
	return inQuery.contains(Key(schema, table)) && !isLinkedTableItself;
}

} // namespace


std::vector<JoinConditionSuggestion>
SuggestJoinConditions(const JoinContext& context, const std::optional<std::string>& defaultSchema, const SchemaLookup& lookup)
{
	std::vector<JoinConditionSuggestion> suggestions;
	const TableReference& joining = context.joiningTable;
	const std::optional<std::string>& joiningSchema = joining.schema ? joining.schema : defaultSchema;
	if (!joiningSchema)
		return suggestions;

	// The table written closest in front of the JOIN comes first
	for (auto earlier = context.earlierTables.rbegin(); earlier != context.earlierTables.rend(); ++earlier) {
		const std::optional<std::string>& earlierSchema = earlier->schema ? earlier->schema : defaultSchema;
		if (!earlierSchema)
			continue;
		AddConditions(suggestions, *earlier, *earlierSchema, joining, *joiningSchema, lookup);
		AddConditions(suggestions, joining, *joiningSchema, *earlier, *earlierSchema, lookup);
	}
	return suggestions;
}


std::vector<JoinTableSuggestion>
SuggestJoinTables(const std::vector<TableReference>& earlierTables, const std::optional<std::string>& defaultSchema,
	const SchemaLookup& lookup)
{
	// Only earlier tables that really exist count; the one written closest in front of the JOIN comes first
	std::vector<KnownTable> known;
	TableKeySet inQuery;
	for (auto earlier = earlierTables.rbegin(); earlier != earlierTables.rend(); ++earlier) {
		const std::optional<std::string>& schema = earlier->schema ? earlier->schema : defaultSchema;
		const std::shared_ptr<const SchemaObjects> objects = schema ? lookup(*schema) : nullptr;
		if (!objects)
			continue;
		const bool exists = std::any_of(objects->tableNames.begin(), objects->tableNames.end(),
			[&](const std::string& name) { return EqualsIgnoreCase(name, earlier->table); });
		if (exists) {
			known.push_back({ *schema, earlier->table, objects });
			inQuery.insert(Key(*schema, earlier->table));
		}
	}

	std::vector<JoinTableSuggestion> suggestions;
	if (known.empty())
		return suggestions;

	// Each table is listed once, in the first group it belongs to
	TableKeySet listed;
	const auto addOnce = [&](JoinTableSuggestion suggestion) {
		if (listed.insert(Key(suggestion.schema, suggestion.table)).second)
			suggestions.push_back(std::move(suggestion));
	};

	// Group 1: tables with a foreign key to one of the earlier tables. Only the keys of the earlier table's own schema are
	// known, so a table of another schema that points here is not found.
	for (const KnownTable& earlier : known) {
		std::vector<std::string> children;
		for (const ForeignKeyLink& link : earlier.objects->foreignKeys) {
			if (EqualsIgnoreCase(link.referencedSchema, earlier.schema) && EqualsIgnoreCase(link.referencedTable, earlier.table)
				&& !IsOtherTableOfQuery(inQuery, earlier.schema, link.table, earlier))
				children.push_back(link.table);
		}
		std::stable_sort(children.begin(), children.end(), Ascii::LessIgnoreCase());
		for (const std::string& child : children)
			addOnce({ earlier.schema, child, JoinTableRelation::kReferencesEarlierTable, earlier.table });
	}

	// Group 2: tables that one of the earlier tables has a foreign key to, possibly in another schema
	for (const KnownTable& earlier : known) {
		std::vector<std::pair<std::string, std::string>> parents;
		for (const ForeignKeyLink& link : earlier.objects->foreignKeys) {
			if (EqualsIgnoreCase(link.table, earlier.table)
				&& !IsOtherTableOfQuery(inQuery, link.referencedSchema, link.referencedTable, earlier))
				parents.emplace_back(link.referencedSchema, link.referencedTable);
		}
		std::stable_sort(parents.begin(), parents.end(),
			[](const auto& left, const auto& right) { return Ascii::LessIgnoreCase()(left.second, right.second); });
		for (const auto& [schema, table] : parents)
			addOnce({ schema, table, JoinTableRelation::kReferencedByEarlierTable, earlier.table });
	}

	// Group 3: every other table of the default schema, in the order the schema lists them
	const std::shared_ptr<const SchemaObjects> defaultObjects = defaultSchema ? lookup(*defaultSchema) : nullptr;
	if (defaultObjects) {
		for (const std::string& name : defaultObjects->tableNames)
			addOnce({ *defaultSchema, name, JoinTableRelation::kOther, "" });
	}
	return suggestions;
}

} // namespace spyhop
