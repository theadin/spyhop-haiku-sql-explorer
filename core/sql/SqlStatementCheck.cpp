#include "core/sql/SqlStatementCheck.h"

#include <algorithm>

#include "core/sql/SqlTokenizer.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace SqlStatementCheck {

bool
IsSelectOnly(std::string_view statement)
{
	// Skip the parentheses of "(SELECT ...) UNION (SELECT ...)"
	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(statement);
	size_t first = 0;
	while (first < tokens.size() && tokens[first].IsSymbol('('))
		first++;
	if (first == tokens.size() || tokens[first].IsWord("SELECT"))
		return true;

	// WITH can also feed a statement that writes
	return tokens[first].IsWord("WITH") && std::none_of(tokens.begin(), tokens.end(), [](const SqlToken& token) {
		return token.IsWord("INSERT") || token.IsWord("UPDATE") || token.IsWord("DELETE") || token.IsWord("REPLACE");
	});
}


std::vector<SqlStatement>
FindNonSelect(const std::vector<SqlStatement>& statements)
{
	std::vector<SqlStatement> found;
	for (const SqlStatement& statement : statements) {
		if (!IsSelectOnly(statement.text))
			found.push_back(statement);
	}
	return found;
}


bool
IsSingleStatement(std::string_view sql)
{
	// One statement, with only blanks behind it
	const std::vector<SqlStatement> statements = SqlStatementSplitter::Split(sql);
	if (statements.size() != 1 || !Ascii::Trim(sql.substr(statements[0].fullEnd)).empty())
		return false;

	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(sql);
	return std::none_of(tokens.begin(), tokens.end(),
		[](const SqlToken& token) { return token.kind == SqlToken::Kind::ExecutableComment; });
}


bool
IsSingleSelect(std::string_view sql)
{
	return IsSingleStatement(sql) && IsSelectOnly(sql);
}


bool
ChangesStructure(std::string_view statement)
{
	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(statement);
	return !tokens.empty() && (tokens[0].IsWord("CREATE") || tokens[0].IsWord("ALTER") || tokens[0].IsWord("DROP")
		|| tokens[0].IsWord("RENAME"));
}


bool
CanExplain(std::string_view statement)
{
	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(statement);
	if (tokens.empty())
		return false;
	for (const char* word : { "SELECT", "INSERT", "UPDATE", "DELETE", "REPLACE", "WITH" }) {
		if (tokens[0].IsWord(word))
			return true;
	}
	return false;
}

} // namespace SqlStatementCheck


std::optional<SqlRunTarget>
SqlRunTarget::Find(std::string_view script, size_t caret, size_t selectionStart, size_t selectionEnd)
{
	// A selection is run exactly as it is
	const std::string_view selected = script.substr(selectionStart, selectionEnd - selectionStart);
	if (!Ascii::Trim(selected).empty())
		return SqlRunTarget{ std::string(selected), selectionStart };

	const std::optional<SqlStatement> statement
		= SqlStatementSplitter::FindAtOffset(SqlStatementSplitter::Split(script), caret);
	return statement ? std::optional<SqlRunTarget>({ statement->text, statement->start }) : std::nullopt;
}

} // namespace spyhop
