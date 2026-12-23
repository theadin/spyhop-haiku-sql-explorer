#include "core/completion/SqlCompletion.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <utility>

#include "core/completion/JoinSuggesters.h"
#include "core/sql/ScriptTableReferences.h"
#include "core/sql/SqlCompletionContext.h"
#include "core/sql/SqlIdentifier.h"
#include "core/sql/SqlKeywords.h"
#include "core/text/Ascii.h"
#include "core/text/Utf8.h"

namespace spyhop {

namespace {

using NameSet = std::set<std::string, Ascii::LessIgnoreCase>;


// A name found in front of a dot, and where it starts (at the opening backtick for a quoted name)
struct NameBefore {
	std::string name;
	size_t start = 0;
};


// Offset where the word that ends at this offset starts
size_t
FindWordStart(std::string_view text, size_t end)
{
	while (end > 0 && Ascii::IsWordCharacter(text[end - 1]))
		end--;
	return end;
}


// Reads the name that ends just before the dot
std::optional<NameBefore>
ReadNameBefore(std::string_view text, size_t dotOffset)
{
	// `quoted name`
	if (dotOffset > 1 && text[dotOffset - 1] == '`') {
		const size_t start = text.rfind('`', dotOffset - 2);
		if (start == std::string_view::npos)
			return std::nullopt;
		return NameBefore{ std::string(text.substr(start + 1, dotOffset - start - 2)), start };
	}

	// Plain name
	const size_t start = FindWordStart(text, dotOffset);
	if (start == dotOffset)
		return std::nullopt;
	return NameBefore{ std::string(text.substr(start, dotOffset - start)), start };
}


// True right behind FROM, JOIN, INTO, UPDATE or TABLE and whitespace, where a table name is expected
bool
ExpectsTable(std::string_view textBeforeWord)
{
	size_t end = textBeforeWord.size();
	while (end > 0 && Ascii::IsSpace(textBeforeWord[end - 1]))
		end--;
	if (end == textBeforeWord.size())
		return false;

	const size_t start = FindWordStart(textBeforeWord, end);
	const std::string_view word = textBeforeWord.substr(start, end - start);
	for (const std::string_view keyword : { "FROM", "JOIN", "INTO", "UPDATE", "TABLE" }) {
		if (Ascii::EqualsIgnoreCase(word, keyword))
			return true;
	}
	return false;
}


// Tells which table names a statement mentions. The words are collected once, because a schema can have thousands of
// tables and the statement can be long.
class MentionedNames {
public:
	explicit MentionedNames(std::string_view statement)
		:
		fStatement(statement)
	{
		size_t i = 0;
		while (i < statement.size()) {
			const size_t start = i;
			while (i < statement.size() && Ascii::IsWordCharacter(statement[i]))
				i++;
			if (i > start)
				fWords.emplace(statement.substr(start, i - start));
			else
				i++;
		}
	}

	bool
	Contains(const std::string& name) const
	{
		if (std::all_of(name.begin(), name.end(), Ascii::IsWordCharacter))
			return fWords.contains(name);

		// A name with spaces or symbols can only be written in backticks
		return Ascii::ContainsIgnoreCase(fStatement, SqlIdentifier::Quote(name));
	}

private:
	std::string_view fStatement;
	NameSet fWords;
};


void
AddColumns(std::vector<CompletionItem>& items, const std::vector<std::string>& columns, const std::string& table)
{
	for (const std::string& column : columns)
		items.push_back({ column, "column (" + table + ")" });
}


// One table of the JOIN list: related tables rank above the others and say what they are related to
CompletionItem
ToJoinTableItem(const JoinTableSuggestion& suggestion, const std::optional<std::string>& defaultSchema)
{
	// A table of another schema is written with its schema, so the query still finds it
	std::string text = SqlIdentifier::QuoteIfNeeded(suggestion.table);
	if (!defaultSchema || !Ascii::EqualsIgnoreCase(suggestion.schema, *defaultSchema))
		text = SqlIdentifier::QuoteIfNeeded(suggestion.schema) + "." + text;

	switch (suggestion.relation) {
		case JoinTableRelation::kReferencesEarlierTable:
			return { text, "table, references " + suggestion.relatedTable, 7, std::nullopt, 1 };
		case JoinTableRelation::kReferencedByEarlierTable:
			return { text, "table, referenced by " + suggestion.relatedTable, 6, std::nullopt, 2 };
		case JoinTableRelation::kOther:
			break;
	}
	return { text, "table", 5, std::nullopt, 3 };
}

} // namespace


size_t
CompletionItem::DisplayLength() const
{
	// The kind is shown as " (kind)", which takes three more characters
	return Utf8::CountCharacters(Name()) + (ShowsKind() ? Utf8::CountCharacters(kind) + 3 : 0);
}


SqlCompletionSource::SqlCompletionSource(SchemaCompletionCache& cache,
	std::function<std::optional<std::string>()> currentSchema)
	:
	fCache(cache),
	fCurrentSchema(std::move(currentSchema))
{
}


std::optional<CompletionResult>
SqlCompletionSource::GetCompletions(std::string_view text, size_t caretOffset)
{
	caretOffset = std::min(caretOffset, text.size());
	const size_t wordStart = FindWordStart(text, caretOffset);

	// Make sure the default schema is (being) cached, so the next request has data
	const std::optional<std::string> schema = fCurrentSchema();
	if (schema)
		fCache.RequestSchema(*schema);

	// Only the tables and aliases of the caret's own statement count, not those of the whole script
	const std::string statementText = SqlCompletionContext::GetStatementText(text, caretOffset);

	// "name." is followed by a member of that table, alias or schema
	if (wordStart > 0 && text[wordStart - 1] == '.') {
		const std::optional<NameBefore> qualifier = ReadNameBefore(text, wordStart - 1);
		if (!qualifier)
			return std::nullopt;

		// "schema.table.": the name in front of the table is its schema
		std::optional<std::string> qualifierSchema;
		if (qualifier->start > 0 && text[qualifier->start - 1] == '.') {
			if (std::optional<NameBefore> before = ReadNameBefore(text, qualifier->start - 1))
				qualifierSchema = std::move(before->name);
		}

		Items members = GetQualifiedMembers(qualifier->name, qualifierSchema, statementText, schema);
		if (members.empty())
			return std::nullopt;
		return CompletionResult{ CompletionResult::Kind::Qualified, wordStart, std::move(members) };
	}

	// General suggestions. Tables written with a schema may live outside the default one, so those schemas are cached too.
	const std::vector<TableReference> references = ScriptTableReferences::Find(statementText);
	RequestKnownSchemas(references);
	return CompletionResult{ CompletionResult::Kind::General, wordStart,
		GetGeneralItems(text.substr(0, wordStart), statementText, schema, references) };
}


std::optional<CompletionResult>
SqlCompletionSource::GetJoinConditions(std::string_view text, size_t caretOffset)
{
	caretOffset = std::min(caretOffset, text.size());
	const std::optional<JoinContext> context = JoinContextParser::Parse(text.substr(0, caretOffset));
	if (!context)
		return std::nullopt;

	// Make sure every schema involved is (being) cached, so the next request has its foreign keys
	const std::optional<std::string> defaultSchema = fCurrentSchema();
	if (defaultSchema)
		fCache.RequestSchema(*defaultSchema);
	RequestKnownSchemas(context->earlierTables);
	RequestKnownSchemas({ context->joiningTable });

	const std::vector<JoinConditionSuggestion> suggestions = SuggestJoinConditions(*context, defaultSchema,
		[this](const std::string& schema) { return fCache.TryGetSchema(schema); });
	if (suggestions.empty())
		return std::nullopt;

	// A space is added in front when the caret touches the table name
	CompletionResult result{ CompletionResult::Kind::JoinCondition, caretOffset, {} };
	for (const JoinConditionSuggestion& suggestion : suggestions) {
		const std::string condition = "ON " + suggestion.condition;
		result.items.push_back({ (context->needsLeadingSpace ? " " : "") + condition, suggestion.source, 0, condition });
	}
	return result;
}


std::optional<CompletionResult>
SqlCompletionSource::GetJoinTables(std::string_view text, size_t caretOffset)
{
	caretOffset = std::min(caretOffset, text.size());
	const std::optional<std::vector<TableReference>> earlierTables
		= JoinContextParser::ParseJoinTarget(text.substr(0, caretOffset));
	if (!earlierTables)
		return std::nullopt;

	// Make sure the schemas involved are (being) cached, so the next request has their tables and foreign keys
	const std::optional<std::string> defaultSchema = fCurrentSchema();
	RequestKnownSchemas(*earlierTables);
	if (defaultSchema)
		fCache.RequestSchema(*defaultSchema);

	const std::vector<JoinTableSuggestion> suggestions = SuggestJoinTables(*earlierTables, defaultSchema,
		[this](const std::string& schema) { return fCache.TryGetSchema(schema); });
	if (suggestions.empty())
		return std::nullopt;

	CompletionResult result{ CompletionResult::Kind::JoinTable, caretOffset, {} };
	for (const JoinTableSuggestion& suggestion : suggestions)
		result.items.push_back(ToJoinTableItem(suggestion, defaultSchema));
	return result;
}


// Columns of a table or alias, or tables of a schema. An alias only counts when the caret's statement declares it.
SqlCompletionSource::Items
SqlCompletionSource::GetQualifiedMembers(const std::string& qualifier, const std::optional<std::string>& qualifierSchema,
	std::string_view statementText, const std::optional<std::string>& currentSchema)
{
	Items items;

	// "schema.table.": the columns of that table in that schema (nothing else can follow)
	if (qualifierSchema) {
		if (const std::optional<std::string> known = FindKnownSchema(*qualifierSchema))
			fCache.RequestSchema(*known);
		AddColumns(items, FindColumns(qualifierSchema, qualifier), qualifier);
		return items;
	}

	// A table of the current schema
	AddColumns(items, FindColumns(currentSchema, qualifier), qualifier);
	if (!items.empty())
		return items;

	// A schema: its tables
	if (const std::optional<std::string> known = FindKnownSchema(qualifier)) {
		fCache.RequestSchema(*known);
		if (const auto objects = fCache.TryGetSchema(*known)) {
			for (const std::string& table : objects->tableNames)
				items.push_back({ table, "table" });
		}
		return items;
	}

	// An alias declared in the statement ("FROM orders o")
	for (const TableReference& reference : ScriptTableReferences::Find(statementText)) {
		if (reference.alias && Ascii::EqualsIgnoreCase(*reference.alias, qualifier)) {
			AddColumns(items, FindColumns(reference.schema ? reference.schema : currentSchema, reference.table), reference.table);
			break;
		}
	}
	return items;
}


SqlCompletionSource::Items
SqlCompletionSource::GetGeneralItems(std::string_view textBeforeWord, std::string_view statementText,
	const std::optional<std::string>& currentSchema, const std::vector<TableReference>& references)
{
	const bool expectsTable = ExpectsTable(textBeforeWord);
	const std::shared_ptr<const SchemaObjects> objects = currentSchema ? fCache.TryGetSchema(*currentSchema) : nullptr;

	// The columns of the tables in the statement. A column of two tables is listed once. None where a table name is
	// expected, because a column cannot go there.
	Items columnItems;
	NameSet seenColumns;
	const auto addColumnsOnce = [&](const std::vector<std::string>& columns, const std::string& table) {
		for (const std::string& column : columns) {
			if (seenColumns.insert(column).second)
				columnItems.push_back({ column, "column (" + table + ")", 3 });
		}
	};
	if (!expectsTable) {
		if (objects) {
			const MentionedNames mentioned(statementText);
			for (const auto& [table, columns] : objects->columnsByTable) {
				if (mentioned.Contains(table))
					addColumnsOnce(columns, table);
			}
		}

		// Tables written with their schema are looked up in that schema
		for (const TableReference& reference : references) {
			if (reference.schema)
				addColumnsOnce(FindColumns(reference.schema, reference.table), reference.table);
		}
	}

	Items tableItems;
	if (objects) {
		for (const std::string& table : objects->tableNames)
			tableItems.push_back({ table, "table", expectsTable ? 5 : 2 });
	}

	// The list shows entries in this order. Tables come first where a table is expected. Columns come first inside a
	// statement ("WHERE |" lists columns before ADD, AFTER, ALL...), but last at the start of one, where a keyword such as
	// SELECT is wanted.
	Items items;
	const auto append = [&items](Items& part) {
		items.insert(items.end(), std::make_move_iterator(part.begin()), std::make_move_iterator(part.end()));
	};
	const bool isStatementStart = SqlCompletionContext::IsStatementStart(textBeforeWord);
	if (!isStatementStart)
		append(columnItems);
	if (expectsTable)
		append(tableItems);
	for (const std::string& keyword : SqlKeywords::Keywords())
		items.push_back({ keyword, "keyword" });
	for (const std::string& dataType : SqlKeywords::DataTypes())
		items.push_back({ dataType, "data type" });
	for (const std::string& function : SqlKeywords::Functions())
		items.push_back({ function, "function" });
	for (const std::string& name : fCache.SchemaNames())
		items.push_back({ name, "schema", 1 });
	if (!expectsTable)
		append(tableItems);
	if (isStatementStart)
		append(columnItems);
	return items;
}


// The columns of a table, or none when the schema is not loaded or has no such table
std::vector<std::string>
SqlCompletionSource::FindColumns(const std::optional<std::string>& schema, const std::string& table) const
{
	const std::shared_ptr<const SchemaObjects> objects = schema ? fCache.TryGetSchema(*schema) : nullptr;
	if (!objects)
		return {};
	const auto found = objects->columnsByTable.find(table);
	return found == objects->columnsByTable.end() ? std::vector<std::string>() : found->second;
}


// The server's own spelling of a schema name (names can be case-sensitive there), or empty when it does not exist
std::optional<std::string>
SqlCompletionSource::FindKnownSchema(const std::string& name) const
{
	for (const std::string& known : fCache.SchemaNames()) {
		if (Ascii::EqualsIgnoreCase(known, name))
			return known;
	}
	return std::nullopt;
}


// Starts caching every named schema that exists on the server. Half-typed names are ignored, so they cost no query.
void
SqlCompletionSource::RequestKnownSchemas(const std::vector<TableReference>& references)
{
	for (const TableReference& reference : references) {
		if (!reference.schema)
			continue;
		if (const std::optional<std::string> known = FindKnownSchema(*reference.schema))
			fCache.RequestSchema(*known);
	}
}

} // namespace spyhop
