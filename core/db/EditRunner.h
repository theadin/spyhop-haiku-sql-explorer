#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/db/DbSession.h"
#include "core/edit/EditStatement.h"
#include "core/model/StatementResult.h"

// Runs edits that the user has reviewed and accepted. Either all of them are kept, or none. (Tables without transactions,
// such as MyISAM, cannot undo anything; there the statements before an error stay.)
namespace spyhop::EditRunner {

struct Outcome {
	// One entry for each statement, for the output log and the history; empty after an error
	std::vector<StatementResult> results;
	std::optional<std::string> errorMessage;
	unsigned int errorNumber = 0;
	// The transaction that was open before is gone as well, after a deadlock or with the connection
	bool isTransactionLost = false;

	bool Succeeded() const { return !errorMessage; }
};

// In auto-commit mode the edits run in a transaction of their own. When the session is already in a transaction
// (joinsTransaction), they become part of it and wait for its COMMIT; an error undoes only these edits.
//
// Each UPDATE or DELETE must hit exactly one row, otherwise nothing is kept: somebody else changed the row meanwhile.
Outcome Run(DbSession& session, const std::vector<EditStatement>& statements, bool joinsTransaction);

// The same for a script the user changed during the review. Its text runs as it is, without the check of the rows.
Outcome RunScript(DbSession& session, const std::vector<std::string>& statements, bool joinsTransaction);

// Why a changed script cannot run as one transaction; empty when it can. COMMIT, ROLLBACK and statements that commit by
// themselves would break the promise that all is kept or nothing.
std::optional<std::string> FindScriptProblem(const std::vector<std::string>& statements);

} // namespace spyhop::EditRunner
