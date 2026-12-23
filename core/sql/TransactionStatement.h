#pragma once

#include <string_view>

// What a statement does to the transaction of its session. Only the first words are looked at. The rules are the same in
// the manuals of both servers.
namespace spyhop::TransactionStatement {

enum class Effect {
	Other,				// it runs inside the current transaction, or on its own in auto-commit mode
	Begin,				// START TRANSACTION or BEGIN: starts one, and commits one that was open
	Commit,
	Rollback,			// but not ROLLBACK TO SAVEPOINT
	ImplicitCommit,		// CREATE, ALTER, DROP, RENAME and TRUNCATE commit what was open
	SetsAutocommit,		// a SET that changes autocommit, so the mode has to be read from the server
	Savepoint			// works inside the transaction and keeps it open
};

Effect Classify(std::string_view statement);

// True for COMMIT AND CHAIN and ROLLBACK AND CHAIN: a new transaction starts at once
bool ChainsNewTransaction(std::string_view statement);

// True when it may change data, so there is something to commit afterwards. Statements that are not understood count.
bool MayChangeData(std::string_view statement);

} // namespace spyhop::TransactionStatement
