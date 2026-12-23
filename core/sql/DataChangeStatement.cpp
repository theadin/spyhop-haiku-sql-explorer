#include "core/sql/DataChangeStatement.h"

#include <algorithm>
#include <initializer_list>

#include "core/text/Ascii.h"

namespace spyhop {

namespace {

using Tokens = std::vector<SqlToken>;

// Words that can stand between UPDATE or DELETE and the table
constexpr std::initializer_list<const char*> kModifiers = { "LOW_PRIORITY", "IGNORE", "QUICK" };

// Words that show that more than one table is involved
constexpr std::initializer_list<const char*> kJoinWords
	= { "JOIN", "INNER", "LEFT", "RIGHT", "CROSS", "STRAIGHT_JOIN", "NATURAL", "USING" };

// Words that end the WHERE condition
constexpr std::initializer_list<const char*> kWhereEnd = { "ORDER", "LIMIT", "RETURNING" };


bool
IsOneOf(const SqlToken& token, std::initializer_list<const char*> words)
{
	return std::any_of(words.begin(), words.end(), [&](const char* word) { return token.IsWord(word); });
}


// Index of the first token outside parentheses that matches, or the end when there is none
template<typename Match>
size_t
FindTopLevel(const Tokens& tokens, size_t start, size_t end, Match matches)
{
	int depth = 0;
	for (size_t i = start; i < end; i++) {
		if (tokens[i].IsSymbol('('))
			depth++;
		else if (tokens[i].IsSymbol(')'))
			depth--;
		else if (depth == 0 && matches(tokens[i]))
			return i;
	}
	return end;
}


bool
IsSymbolAt(const Tokens& tokens, size_t index, char symbol)
{
	return index < tokens.size() && tokens[index].IsSymbol(symbol);
}


// True when the column is compared with "=", "<=>" or IN somewhere in the condition
bool
IsPinned(const Tokens& tokens, const std::string& column)
{
	for (size_t i = 0; i < tokens.size(); i++) {
		const SqlToken& token = tokens[i];
		if ((token.kind != SqlToken::Kind::Word && token.kind != SqlToken::Kind::QuotedName)
			|| !Ascii::EqualsIgnoreCase(token.value, column)) {
			continue;
		}

		// "column = ...", "column <=> ..." or "column IN (...)"
		if (IsSymbolAt(tokens, i + 1, '=')
			|| (IsSymbolAt(tokens, i + 1, '<') && IsSymbolAt(tokens, i + 2, '=') && IsSymbolAt(tokens, i + 3, '>'))
			|| (i + 1 < tokens.size() && tokens[i + 1].IsWord("IN"))) {
			return true;
		}

		// "... = column", but not "<=", ">=" or "!="
		if (i >= 1 && tokens[i - 1].IsSymbol('=')
			&& !(i >= 2 && (tokens[i - 2].IsSymbol('<') || tokens[i - 2].IsSymbol('>') || tokens[i - 2].IsSymbol('!')))) {
			return true;
		}
	}
	return false;
}


// The schema of a "USE name" statement
std::optional<std::string>
ReadUseSchema(std::string_view statement)
{
	const Tokens tokens = SqlTokenizer::Tokenize(statement);
	if (tokens.size() == 2 && tokens[0].IsWord("USE")
		&& (tokens[1].kind == SqlToken::Kind::Word || tokens[1].kind == SqlToken::Kind::QuotedName)) {
		return tokens[1].value;
	}
	return std::nullopt;
}


std::string
Join(const std::vector<std::string>& names)
{
	std::string text;
	for (const std::string& name : names)
		text += (text.empty() ? "" : ", ") + name;
	return text;
}

} // namespace


bool
DataChange::WhereCoversKey(const std::vector<std::string>& keyColumns) const
{
	if (!hasWhere || keyColumns.empty())
		return false;

	// "id = 1 OR name = 'x'" matches more rows than the one with id 1
	const auto isOr = [](const SqlToken& token) { return token.IsWord("OR") || token.IsWord("XOR"); };
	if (FindTopLevel(whereTokens, 0, whereTokens.size(), isOr) < whereTokens.size())
		return false;
	return std::all_of(keyColumns.begin(), keyColumns.end(),
		[this](const std::string& column) { return IsPinned(whereTokens, column); });
}


std::optional<DataChange>
ParseDataChange(std::string_view statement)
{
	const Tokens tokens = SqlTokenizer::Tokenize(statement);
	if (tokens.empty())
		return std::nullopt;

	// Which statement is it?
	DataChange change;
	if (tokens[0].IsWord("UPDATE"))
		change.kind = DataChange::Kind::Update;
	else if (tokens[0].IsWord("DELETE"))
		change.kind = DataChange::Kind::Delete;
	else
		return std::nullopt;

	size_t position = 1;
	while (position < tokens.size() && IsOneOf(tokens[position], kModifiers))
		position++;

	// "DELETE FROM table"; a DELETE without FROM behind it is the form for several tables
	bool isSingleTableForm = true;
	if (change.kind == DataChange::Kind::Delete) {
		isSingleTableForm = position < tokens.size() && tokens[position].IsWord("FROM");
		if (isSingleTableForm)
			position++;
	}

	// The table name, with or without a schema
	if (isSingleTableForm && position < tokens.size() && tokens[position].IsName()) {
		change.table = tokens[position].value;
		position++;
		if (position + 1 < tokens.size() && tokens[position].IsSymbol('.') && tokens[position + 1].IsName()) {
			change.schema = change.table;
			change.table = tokens[position + 1].value;
			position += 2;
		}
	}

	// The part with the tables ends at SET, or for DELETE at WHERE, ORDER or LIMIT. A comma or a join in it means several
	// tables.
	const size_t end = tokens.size();
	const auto isWhereEnd = [](const SqlToken& token) { return IsOneOf(token, kWhereEnd); };
	const size_t tablePartEnd = FindTopLevel(tokens, position, end, [&](const SqlToken& token) {
		return change.kind == DataChange::Kind::Update ? token.IsWord("SET") : token.IsWord("WHERE") || isWhereEnd(token);
	});
	const size_t severalTables = FindTopLevel(tokens, position, tablePartEnd,
		[](const SqlToken& token) { return token.IsSymbol(',') || IsOneOf(token, kJoinWords); });
	if (severalTables < tablePartEnd) {
		change.table.reset();
		change.schema.reset();
	}

	// The condition runs to ORDER BY or LIMIT, or to the end
	const size_t where = FindTopLevel(tokens, position, end, [](const SqlToken& token) { return token.IsWord("WHERE"); });
	if (where < end) {
		change.hasWhere = true;
		change.whereTokens.assign(tokens.begin() + where + 1,
			tokens.begin() + FindTopLevel(tokens, where + 1, end, isWhereEnd));
	}
	return change;
}


std::vector<RiskyStatement>
FindRiskyChanges(const std::vector<SqlStatement>& statements, const std::optional<std::string>& defaultSchema,
	const PrimaryKeyLookup& primaryKeyOf)
{
	std::vector<RiskyStatement> risky;
	std::optional<std::string> currentSchema = defaultSchema;
	for (const SqlStatement& statement : statements) {
		// A USE earlier in the script changes which schema the later names belong to
		if (const std::optional<std::string> schema = ReadUseSchema(statement.text)) {
			currentSchema = schema;
			continue;
		}

		const std::optional<DataChange> change = ParseDataChange(statement.text);
		if (!change)
			continue;

		// These two need no look at the table
		if (!change->hasWhere) {
			risky.push_back({ statement, "it has no WHERE, so it changes every row" });
			continue;
		}
		if (!change->table) {
			risky.push_back({ statement,
				"it uses several tables, so its WHERE cannot be checked against a primary key" });
			continue;
		}

		// Compare the WHERE with the primary key. A table that cannot be looked up may not exist; the statement itself will
		// say so.
		const std::optional<std::string>& schema = change->schema ? change->schema : currentSchema;
		if (!schema)
			continue;
		std::vector<std::string> keyColumns;
		try {
			keyColumns = primaryKeyOf(*schema, *change->table);
		} catch (const std::exception&) {
			continue;
		}
		if (keyColumns.empty()) {
			risky.push_back({ statement, "table " + *change->table
				+ " has no primary key (or does not exist), so its WHERE cannot be checked" });
		} else if (!change->WhereCoversKey(keyColumns)) {
			risky.push_back({ statement, "its WHERE does not use the primary key (" + Join(keyColumns)
				+ "), so it may change many rows" });
		}
	}
	return risky;
}

} // namespace spyhop
