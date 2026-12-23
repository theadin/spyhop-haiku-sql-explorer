#include "core/sql/JoinContextParser.h"

#include <algorithm>
#include <initializer_list>

#include "core/sql/SqlStatementSplitter.h"
#include "core/text/Ascii.h"

namespace spyhop::JoinContextParser {

namespace {

bool
IsAnyWord(const SqlToken& token, std::initializer_list<std::string_view> words)
{
	return std::any_of(words.begin(), words.end(), [&](std::string_view word) { return token.IsWord(word); });
}


// Words after which a comma no longer separates the tables of a FROM list
bool
EndsFromList(const SqlToken& token)
{
	return IsAnyWord(token, { "WHERE", "GROUP", "HAVING", "ORDER", "LIMIT", "UNION", "WINDOW", "INTO", "FOR", "SELECT", "SET",
		"ON", "USING" });
}


// The tables seen at one parenthesis level, and the last one that could still get an ON condition
struct Level {
	std::vector<TableReference> references;
	bool inFromList = false;
	std::optional<TableReference> pendingReference;
	// Token index just behind the pending reference
	size_t pendingEnd = 0;
	bool pendingTakesCondition = false;

	void
	ForgetPending()
	{
		pendingReference.reset();
		pendingTakesCondition = false;
	}
};


// Only the statement the caret is in matters: earlier statements end with a semicolon or a custom delimiter
std::vector<SqlToken>
TokenizeCurrentStatement(std::string_view textBeforeCaret)
{
	const SqlScanResult scan = SqlStatementSplitter::ScanChunk(textBeforeCaret, SqlStatementSplitter::kDefaultDelimiter);
	return SqlTokenizer::Tokenize(textBeforeCaret.substr(scan.consumedLength));
}


// "CROSS JOIN" and "NATURAL [LEFT] JOIN" have no ON clause: look at the words in front of the JOIN
bool
IsCrossOrNaturalJoin(const std::vector<SqlToken>& tokens, size_t joinIndex)
{
	for (size_t i = joinIndex; i-- > 0;) {
		if (IsAnyWord(tokens[i], { "CROSS", "NATURAL" }))
			return true;
		if (!IsAnyWord(tokens[i], { "INNER", "LEFT", "RIGHT", "OUTER" }))
			return false;
	}
	return false;
}


// Walks the tokens and returns the parenthesis level the caret is in. Every level keeps its own list of tables, so a
// subquery never leaks tables into the level the caret is in.
Level
FindCurrentLevel(const std::vector<SqlToken>& tokens)
{
	std::vector<Level> levels(1);

	size_t i = 0;
	while (i < tokens.size()) {
		const SqlToken& token = tokens[i];

		// Parentheses open and close levels
		if (token.IsSymbol('(')) {
			levels.emplace_back();
			i++;
			continue;
		}
		if (token.IsSymbol(')')) {
			if (levels.size() > 1)
				levels.pop_back();

			// What came before the group ends here; a derived table is not a table we know
			levels.back().ForgetPending();
			i++;
			continue;
		}

		Level& level = levels.back();
		if (EndsFromList(token))
			level.inFromList = false;

		// Only FROM, JOIN and a comma in a FROM list are followed by a table
		const bool isFrom = token.IsWord("FROM");
		const bool isJoin = token.IsWord("JOIN");
		const bool isListComma = token.IsSymbol(',') && level.inFromList;
		if (!isFrom && !isJoin && !isListComma) {
			i++;
			continue;
		}
		if (isFrom)
			level.inFromList = true;

		size_t next = i + 1;
		std::optional<TableReference> reference = ReadTableReference(tokens, next);
		if (!reference) {
			level.ForgetPending();
			i++;
			continue;
		}

		// FROM and commas never take an ON; a JOIN does, except CROSS and NATURAL joins
		level.references.push_back(*reference);
		level.pendingReference = std::move(reference);
		level.pendingEnd = next;
		level.pendingTakesCondition = isJoin && !IsCrossOrNaturalJoin(tokens, i);
		i = next;
	}

	// The level the last token belongs to is the one the caret is in
	return std::move(levels.back());
}


bool
EndsWithSpace(std::string_view text)
{
	return !text.empty() && Ascii::IsSpace(text.back());
}

} // namespace


std::optional<JoinContext>
Parse(std::string_view textBeforeCaret)
{
	const std::vector<SqlToken> tokens = TokenizeCurrentStatement(textBeforeCaret);
	Level current = FindCurrentLevel(tokens);

	// The last table must have been joined (not just named in FROM) and nothing may follow it
	if (!current.pendingReference || !current.pendingTakesCondition || current.pendingEnd != tokens.size())
		return std::nullopt;

	// "JOIN bubu b" with the caret right behind the b: the alias may still be half typed
	const bool endsWithSpace = EndsWithSpace(textBeforeCaret);
	if (!endsWithSpace && current.pendingReference->alias)
		return std::nullopt;

	current.references.pop_back();
	return JoinContext{ std::move(current.references), std::move(*current.pendingReference), !endsWithSpace };
}


std::optional<std::vector<TableReference>>
ParseJoinTarget(std::string_view textBeforeCaret)
{
	// The keyword must be finished: "JOIN" with the caret touching it may still become a longer word
	if (!EndsWithSpace(textBeforeCaret))
		return std::nullopt;

	// The last thing written must be the JOIN keyword itself (comments are not tokens)
	const std::vector<SqlToken> tokens = TokenizeCurrentStatement(textBeforeCaret);
	if (tokens.empty() || !tokens.back().IsWord("JOIN"))
		return std::nullopt;

	// The keyword read no table, so every table of its level was written before it
	return FindCurrentLevel(tokens).references;
}


std::optional<TableReference>
ReadTableReference(const std::vector<SqlToken>& tokens, size_t& position)
{
	const auto isNameAt = [&](size_t index) { return index < tokens.size() && tokens[index].IsName(); };

	size_t next = position;
	if (!isNameAt(next))
		return std::nullopt;
	TableReference reference;
	reference.table = tokens[next++].value;

	// "schema.table": what was read first is the schema
	if (isNameAt(next + 1) && tokens[next].IsSymbol('.')) {
		reference.schema = std::move(reference.table);
		reference.table = tokens[next + 1].value;
		next += 2;
	}

	// The alias: "AS name", or just a name (reserved words such as ON, LEFT and WHERE are never aliases)
	if (isNameAt(next + 1) && tokens[next].IsWord("AS")) {
		reference.alias = tokens[next + 1].value;
		next += 2;
	} else if (isNameAt(next))
		reference.alias = tokens[next++].value;

	position = next;
	return reference;
}

} // namespace spyhop::JoinContextParser
