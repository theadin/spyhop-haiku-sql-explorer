#include "core/sql/SqlCompletionContext.h"

#include <algorithm>
#include <vector>

#include "core/sql/SqlStatementSplitter.h"
#include "core/sql/SqlTokenizer.h"
#include "core/text/Ascii.h"

namespace spyhop::SqlCompletionContext {

namespace {

// Functions whose brackets hold "something FROM value". MySQL and MariaDB both have all of them.
bool
IsValueFunction(const SqlToken& token)
{
	return token.IsWord("EXTRACT") || token.IsWord("TRIM") || token.IsWord("SUBSTRING") || token.IsWord("SUBSTR");
}


// The tokens of the statement the caret is in, i.e. those after the last ";". Empty when the caret still touches the last
// word, because that word is then still being typed.
std::vector<SqlToken>
CurrentStatementTokens(std::string_view textBeforeCaret)
{
	if (textBeforeCaret.empty() || !Ascii::IsSpace(textBeforeCaret.back()))
		return {};

	std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(textBeforeCaret);
	const auto lastSemicolon = std::find_if(tokens.rbegin(), tokens.rend(),
		[](const SqlToken& token) { return token.IsSymbol(';'); });
	tokens.erase(tokens.begin(), lastSemicolon.base());
	return tokens;
}

} // namespace


bool
IsStatementStart(std::string_view textBeforeWord)
{
	// The tokenizer drops whitespace and comments and keeps a string as one token, so a ";" inside a string or a comment is
	// not mistaken for the end of a statement
	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(textBeforeWord);
	return tokens.empty() || tokens.back().IsSymbol(';');
}


std::string
GetStatementText(std::string_view script, size_t caretOffset)
{
	caretOffset = std::min(caretOffset, script.size());

	for (const SqlStatement& statement : SqlStatementSplitter::Split(script)) {
		// The caret is in the space in front of this statement. Statements are in order, so none before it owns the caret.
		if (caretOffset < statement.start)
			return "";

		// A statement ended by its delimiter owns the caret up to the delimiter; right behind it the next statement begins.
		// A last statement with no delimiter owns the caret up to the end of the script.
		const std::string_view behindText = script.substr(statement.end, statement.fullEnd - statement.end);
		const bool isTerminated = !Ascii::Trim(behindText).empty();
		if (isTerminated ? caretOffset < statement.fullEnd : caretOffset <= statement.fullEnd)
			return statement.text;
	}
	return "";
}


bool
IsRightAfterConditionKeyword(std::string_view textBeforeCaret)
{
	std::vector<SqlToken> tokens = CurrentStatementTokens(textBeforeCaret);
	if (tokens.empty())
		return false;

	// Split off the last word; what is left is the statement before it
	const SqlToken keyword = tokens.back();
	tokens.pop_back();

	if (keyword.IsWord("WHERE"))
		return true;

	// "CREATE OR REPLACE VIEW ..." has an OR that is not a condition
	if (keyword.IsWord("OR"))
		return tokens.empty() || !tokens.back().IsWord("CREATE");

	// A join condition: some JOIN must come before the ON
	if (keyword.IsWord("ON")) {
		return std::any_of(tokens.begin(), tokens.end(),
			[](const SqlToken& token) { return token.IsWord("JOIN"); });
	}

	// The AND of a BETWEEN is followed by a value, any other AND by a column. Every BETWEEN claims the first AND after it, so
	// an AND that is left over joins conditions.
	if (keyword.IsWord("AND")) {
		int openBetweens = 0;
		for (const SqlToken& token : tokens) {
			if (token.IsWord("BETWEEN"))
				openBetweens++;
			else if (token.IsWord("AND") && openBetweens > 0)
				openBetweens--;
		}
		return openBetweens == 0;
	}

	return false;
}


bool
IsRightAfterFrom(std::string_view textBeforeCaret)
{
	const std::vector<SqlToken> tokens = CurrentStatementTokens(textBeforeCaret);
	if (tokens.empty() || !tokens.back().IsWord("FROM"))
		return false;

	// Walk back to the innermost parenthesis that is still open at the FROM. A ")" on the way belongs to a "(" further back,
	// which is skipped together with it.
	int closedParentheses = 0;
	for (size_t i = tokens.size() - 1; i-- > 0;) {
		if (tokens[i].IsSymbol(')')) {
			closedParentheses++;
		} else if (tokens[i].IsSymbol('(')) {
			if (closedParentheses > 0) {
				closedParentheses--;
				continue;
			}

			// A FROM directly in the brackets of EXTRACT, TRIM or SUBSTRING is followed by a value. The bracket of a subquery
			// follows FROM, IN or a comma, so its FROM still expects a table.
			return i == 0 || !IsValueFunction(tokens[i - 1]);
		}
	}
	return true;
}


bool
IsInsideComment(std::string_view script, size_t offset)
{
	// Go from one comment or quoted text to the next, until the offset is reached
	size_t position = 0;
	while (position < offset) {
		const char character = script[position];
		if (SqlStatementSplitter::IsLineCommentStart(script, position)) {
			// The end of the line still belongs to the comment
			position = SqlStatementSplitter::SkipToLineEnd(script, position);
			if (offset <= position)
				return true;
		} else if (script.substr(position, 2) == "/*") {
			position = SqlStatementSplitter::SkipBlockComment(script, position);
			if (offset < position || (offset == position && !script.substr(0, position).ends_with("*/")))
				return true;
		} else if (character == '\'' || character == '"' || character == '`') {
			position = SqlStatementSplitter::SkipQuoted(script, position, character);
		} else {
			position++;
		}
	}
	return false;
}

} // namespace spyhop::SqlCompletionContext
