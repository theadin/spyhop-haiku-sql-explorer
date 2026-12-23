#include "core/db/QueryExecutor.h"

#include <chrono>
#include <memory>
#include <new>

#include "core/db/DbError.h"
#include "core/sql/SqlLimit.h"

namespace spyhop::QueryExecutor {

namespace {

constexpr const char* kCancelledMessage = "Execution cancelled.";


// Marks a result set as incomplete unless it was read to its end or to the row limit
class InterruptGuard {
public:
	explicit InterruptGuard(ResultSet& resultSet)
		:
		fResultSet(resultSet)
	{
	}

	~InterruptGuard()
	{
		if (!fIsComplete)
			fResultSet.SetInterrupted();
	}

	void SetComplete() { fIsComplete = true; }

private:
	ResultSet& fResultSet;
	bool fIsComplete = false;
};


// Reads the rows of the current result to the end or to the row limit
void
ReadRows(StatementConnection& connection, ResultSet& resultSet, int rowLimit)
{
	InterruptGuard guard(resultSet);
	std::vector<CellValue> values;
	int rowCount = 0;
	while (connection.ReadRow(values)) {
		// There are more rows than the limit allows
		if (rowLimit > 0 && rowCount == rowLimit) {
			resultSet.SetTruncated();
			guard.SetComplete();
			return;
		}
		resultSet.AddRow(values);
		rowCount++;
	}

	// Some statements end without an error when they are stopped, for example SELECT SLEEP(10) on MySQL
	if (connection.IsStopRequested())
		throw DbError(kCancelledMessage, DbError::kQueryInterrupted);
	guard.SetComplete();
}

} // namespace


StatementResult
Execute(StatementConnection& connection, const std::string& sql, int rowLimit, QueryRunMonitor* monitor)
{
	// A LIMIT in the statement decides for itself how many rows come back, even when that is more
	if (rowLimit > 0 && SqlLimit::HasTopLevelLimit(sql))
		rowLimit = 0;

	StatementResult result;
	result.sql = sql;
	const auto started = std::chrono::steady_clock::now();
	const auto elapsed = [started] { return Seconds(std::chrono::steady_clock::now() - started); };
	bool abandon = false;

	try {
		// The rows are read one by one later, so this is about the time the server worked on the statement
		connection.Start(sql);
		result.executeTime = elapsed();
		if (monitor != nullptr)
			monitor->MarkServerAnswered();

		do {
			if (connection.Columns().empty())
				continue;

			// The set belongs to the result before its rows are read, so after a stop the rows that arrived are still there
			const auto resultSet = std::make_shared<ResultSet>(connection.Columns());
			result.resultSets.push_back(resultSet);
			if (monitor != nullptr)
				monitor->BeginResultSet(resultSet);
			ReadRows(connection, *resultSet, rowLimit);
			abandon = resultSet->IsTruncated();
		} while (!abandon && connection.NextResult());

		result.rowsAffected = connection.RowsAffected();
		result.lastInsertId = connection.LastInsertId();
	} catch (const DbError& error) {
		// The server reports a stopped statement as an error
		result.wasCancelled = connection.IsStopRequested() && !error.IsConnectionLost();
		result.errorMessage = result.wasCancelled ? kCancelledMessage : error.what();
		result.errorNumber = error.Number();
	} catch (const std::bad_alloc&) {
		result.errorMessage = "There is not enough memory for the rest of the result. Use a smaller row limit.";
		abandon = true;
	} catch (const std::exception& error) {
		result.errorMessage = error.what();
		abandon = true;
	}

	// Measured before the connection is cleaned up: that is not part of the statement
	result.duration = elapsed();
	connection.Finish(abandon);
	if (monitor != nullptr)
		monitor->MarkFinished();
	return result;
}

} // namespace spyhop::QueryExecutor
