#include "core/sql/TransactionStatement.h"

#include <algorithm>

#include "core/sql/SqlStatementCheck.h"
#include "core/sql/SqlTokenizer.h"

namespace spyhop::TransactionStatement {

namespace {

bool
HasWord(const std::vector<SqlToken>& tokens, std::string_view word)
{
	return std::any_of(tokens.begin(), tokens.end(), [&](const SqlToken& token) { return token.IsWord(word); });
}


bool
StartsWithOneOf(const std::vector<SqlToken>& tokens, std::initializer_list<std::string_view> words)
{
	return std::any_of(words.begin(), words.end(), [&](std::string_view word) { return tokens[0].IsWord(word); });
}

} // namespace


Effect
Classify(std::string_view statement)
{
	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(statement);
	if (tokens.empty())
		return Effect::Other;
	const auto secondIs = [&](std::string_view word) { return tokens.size() > 1 && tokens[1].IsWord(word); };

	// MariaDB's "BEGIN NOT ATOMIC ... END" is a block of statements and starts no transaction
	if (tokens[0].IsWord("START") && secondIs("TRANSACTION"))
		return Effect::Begin;
	if (tokens[0].IsWord("BEGIN"))
		return tokens.size() == 1 || (tokens.size() == 2 && secondIs("WORK")) ? Effect::Begin : Effect::Other;

	if (tokens[0].IsWord("COMMIT"))
		return Effect::Commit;
	if (tokens[0].IsWord("ROLLBACK"))
		return HasWord(tokens, "TO") ? Effect::Savepoint : Effect::Rollback;
	if (tokens[0].IsWord("SAVEPOINT") || (tokens[0].IsWord("RELEASE") && secondIs("SAVEPOINT")))
		return Effect::Savepoint;
	if (tokens[0].IsWord("SET") && HasWord(tokens, "autocommit"))
		return Effect::SetsAutocommit;

	// Other statements commit too, for example GRANT. They are left out on purpose: to think that changes still wait only
	// costs a question, to think that they are committed could close a tab without one.
	if (StartsWithOneOf(tokens, { "CREATE", "ALTER", "DROP", "RENAME", "TRUNCATE" }))
		return secondIs("TEMPORARY") ? Effect::Other : Effect::ImplicitCommit;
	return Effect::Other;
}


bool
ChainsNewTransaction(std::string_view statement)
{
	// "AND NO CHAIN" has a word in between
	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(statement);
	for (size_t i = 0; i + 1 < tokens.size(); i++) {
		if (tokens[i].IsWord("AND") && tokens[i + 1].IsWord("CHAIN"))
			return true;
	}
	return false;
}


bool
MayChangeData(std::string_view statement)
{
	if (SqlStatementCheck::IsSelectOnly(statement))
		return false;
	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(statement);
	return tokens.empty() || !StartsWithOneOf(tokens, { "SHOW", "EXPLAIN", "DESCRIBE", "DESC", "USE", "HELP", "SET" });
}

} // namespace spyhop::TransactionStatement
