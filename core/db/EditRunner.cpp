#include "core/db/EditRunner.h"

#include <chrono>
#include <functional>

#include "core/db/DbError.h"
#include "core/sql/TransactionStatement.h"
#include "core/text/NumberText.h"

namespace spyhop::EditRunner {

namespace {

const std::string kSavepoint = "spyhop_apply";


StatementResult
RunOne(DbSession& session, const std::string& sql, const std::vector<SqlParameter>& parameters, const std::string& shownSql)
{
	StatementResult result;
	result.sql = shownSql;
	const auto start = std::chrono::steady_clock::now();
	result.rowsAffected = session.Execute(sql, parameters);
	result.duration = std::chrono::steady_clock::now() - start;
	return result;
}


Outcome
RunAsOne(DbSession& session, bool joinsTransaction, const std::function<std::vector<StatementResult>()>& run)
{
	Outcome outcome;
	bool isCommitting = false;
	try {
		session.Execute(joinsTransaction ? "SAVEPOINT " + kSavepoint : "START TRANSACTION");
		outcome.results = run();
		isCommitting = !joinsTransaction;
		session.Execute(joinsTransaction ? "RELEASE SAVEPOINT " + kSavepoint : "COMMIT");
		return outcome;
	} catch (const DbError& error) {
		outcome.errorMessage = error.what();
		outcome.errorNumber = error.Number();
		outcome.isTransactionLost = joinsTransaction && error.IsConnectionLost();
	} catch (const std::exception& error) {
		outcome.errorMessage = error.what();
	}
	outcome.results.clear();

	// Undo these statements. When that fails inside the tab's transaction, the server has already undone all of it: a
	// deadlock does that, and it takes the savepoint with it.
	try {
		session.Execute(joinsTransaction ? "ROLLBACK TO SAVEPOINT " + kSavepoint : "ROLLBACK");
	} catch (const std::exception&) {
		outcome.isTransactionLost = joinsTransaction;
	}

	// With the answer to a COMMIT lost, nobody knows what the server did
	if (isCommitting && outcome.errorNumber != 0 && DbError("", outcome.errorNumber).IsConnectionLost()) {
		*outcome.errorMessage += "\n\nThe connection was lost while the changes were being saved. They may or may not have "
			"been saved: read the rows again before you repeat them.";
	}
	return outcome;
}

} // namespace


Outcome
Run(DbSession& session, const std::vector<EditStatement>& statements, bool joinsTransaction)
{
	return RunAsOne(session, joinsTransaction, [&] {
		std::vector<StatementResult> results;
		for (const EditStatement& statement : statements) {
			results.push_back(RunOne(session, statement.sql, statement.parameters, statement.previewSql));
			const int64_t rowCount = results.back().rowsAffected;
			if (statement.expectsSingleRow && rowCount != 1) {
				throw std::runtime_error("Expected exactly 1 row to be affected, but it was "
					+ NumberText::WithThousands(rowCount) + ". Somebody else may have changed or deleted the row.\n\n"
					+ statement.previewSql);
			}
		}
		return results;
	});
}


Outcome
RunScript(DbSession& session, const std::vector<std::string>& statements, bool joinsTransaction)
{
	return RunAsOne(session, joinsTransaction, [&] {
		std::vector<StatementResult> results;
		for (const std::string& statement : statements)
			results.push_back(RunOne(session, statement, {}, statement));
		return results;
	});
}


std::optional<std::string>
FindScriptProblem(const std::vector<std::string>& statements)
{
	for (const std::string& statement : statements) {
		if (TransactionStatement::Classify(statement) != TransactionStatement::Effect::Other) {
			return "The script runs as one transaction, so that either all of it is saved or nothing. This statement would end "
				"or change the transaction, so it cannot be part of it:\n\n" + statement;
		}
	}
	return std::nullopt;
}

} // namespace spyhop::EditRunner
