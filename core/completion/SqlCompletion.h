#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/completion/SchemaCompletionCache.h"
#include "core/sql/JoinContextParser.h"

namespace spyhop {

// One entry of the autocomplete list
struct CompletionItem {
	// What is inserted, and what typed letters are compared with
	std::string text;

	// "keyword", "table", "column (orders)"...: shown behind the name
	std::string kind;

	// Entries with a higher number are preferred
	int priority = 0;

	// What the list shows when it differs from the inserted text (the "ON a.x = b.y" suggestions)
	std::optional<std::string> displayText = std::nullopt;

	// 1, 2, 3...: entries of the same group are listed together, with a line between groups. 0 is no group.
	int group = 0;

	const std::string& Name() const { return displayText ? *displayText : text; }

	// True when the list shows the kind behind the name, as in "bubu (table)"
	bool ShowsKind() const { return !displayText; }

	// Number of characters the entry shows, used to size the list
	size_t DisplayLength() const;

	// Table entries can also have kinds such as "table, references orders"
	bool IsTable() const { return kind.starts_with("table"); }
	bool IsColumn() const { return kind.starts_with("column"); }
};


// The suggestions for a caret position
struct CompletionResult {
	enum class Kind {
		General,
		// Members of a table, alias or schema, after "name."
		Qualified,
		// "ON a.x = b.y" after a JOIN: Enter or Tab accepts, anything else dismisses
		JoinCondition,
		// The tables behind "JOIN ": nothing is typed yet, so a typed symbol dismisses the list
		JoinTable
	};

	Kind kind = Kind::General;

	// Byte offset where the word that will be replaced starts
	size_t startOffset = 0;

	// In the order they are listed
	std::vector<CompletionItem> items;
};


// Autocomplete from the SQL keywords and the cached schema. After "table." (or an alias, or "schema.") it offers columns
// or tables; elsewhere it offers keywords, functions, tables and the columns of the tables in the caret's statement.
class SqlCompletionSource {
public:
	// currentSchema gives the default schema, or empty when none is selected
	SqlCompletionSource(SchemaCompletionCache& cache, std::function<std::optional<std::string>()> currentSchema);

	std::optional<CompletionResult> GetCompletions(std::string_view text, size_t caretOffset);

	// The ON conditions the foreign keys suggest when the caret is right behind "JOIN table [alias]". Empty when the caret
	// is somewhere else or no foreign key links the tables.
	std::optional<CompletionResult> GetJoinConditions(std::string_view text, size_t caretOffset);

	// The tables to join when the caret is right behind "JOIN ": related tables first, then all others. Empty when the
	// caret is somewhere else or the table before the JOIN is not a known table.
	std::optional<CompletionResult> GetJoinTables(std::string_view text, size_t caretOffset);

private:
	using Items = std::vector<CompletionItem>;

	Items GetQualifiedMembers(const std::string& qualifier, const std::optional<std::string>& qualifierSchema,
		std::string_view statementText, const std::optional<std::string>& currentSchema);
	Items GetGeneralItems(std::string_view textBeforeWord, std::string_view statementText,
		const std::optional<std::string>& currentSchema, const std::vector<TableReference>& references);

	std::vector<std::string> FindColumns(const std::optional<std::string>& schema, const std::string& table) const;
	std::optional<std::string> FindKnownSchema(const std::string& name) const;
	void RequestKnownSchemas(const std::vector<TableReference>& references);

	SchemaCompletionCache& fCache;
	std::function<std::optional<std::string>()> fCurrentSchema;
};

} // namespace spyhop
