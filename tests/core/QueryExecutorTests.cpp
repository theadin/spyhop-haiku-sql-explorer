// Ported from QueryExecutorPartialRowsTests.cs in the C# app. A fake connection plays the server.
#include <doctest/doctest.h>

#include <new>
#include <optional>
#include <string>
#include <vector>

#include "core/db/DbError.h"
#include "core/db/QueryExecutor.h"

using namespace spyhop;

namespace {

class FakeConnection : public StatementConnection {
public:
	// Rows of each result; -1 is a result without columns
	std::vector<int> results{ 5 };

	// After this many rows of a result the read fails with this error
	int failAfterRows = -1;
	DbError error{ "Lock wait timeout exceeded", 1205 };
	std::optional<DbError> startError;
	bool isOutOfMemory = false;
	bool isStopRequested = false;

	// What the executor did
	int finishCount = 0;
	bool wasAbandoned = false;

	void
	Start(const std::string&) override
	{
		if (startError)
			throw *startError;
		fResult = -1;
		NextResult();
	}

	const std::vector<ResultColumn>& Columns() const override { return fColumns; }

	bool
	ReadRow(std::vector<CellValue>& values) override
	{
		if (fRow == failAfterRows) {
			if (isOutOfMemory)
				throw std::bad_alloc();
			throw error;
		}
		if (fRow >= results[fResult])
			return false;
		fText = std::to_string(fRow++);
		values = { fText };
		return true;
	}

	bool
	NextResult() override
	{
		if (++fResult >= static_cast<int>(results.size()))
			return false;
		fRow = 0;
		fColumns.clear();
		if (results[fResult] >= 0)
			fColumns.push_back({ "id", "INT", ValueKind::Number });
		return true;
	}

	int64_t RowsAffected() const override { return results.back() < 0 ? 3 : -1; }
	uint64_t LastInsertId() const override { return results.back() < 0 ? 42 : 0; }

	void
	Finish(bool abandon) noexcept override
	{
		finishCount++;
		wasAbandoned = abandon;
	}

	bool IsStopRequested() const override { return isStopRequested; }

private:
	std::vector<ResultColumn> fColumns;
	int fResult = -1;
	int fRow = 0;
	std::string fText;
};

} // namespace


TEST_CASE("Query executor: a result is read to its end")
{
	FakeConnection connection;
	QueryRunMonitor monitor;
	const StatementResult result = QueryExecutor::Execute(connection, "SELECT id FROM small", 0, &monitor);
	CHECK(result.Succeeded());
	REQUIRE(result.resultSets.size() == 1);
	const ResultSet& set = *result.resultSets[0];
	CHECK(set.RowCount() == 5);
	CHECK(set.Cell(4, 0) == CellValue("4"));
	CHECK_FALSE(set.IsInterrupted());
	CHECK_FALSE(set.IsTruncated());
	CHECK(result.rowsAffected == -1);
	CHECK(result.executeTime.has_value());
	CHECK(result.FetchTime().has_value());
	CHECK(connection.finishCount == 1);
	CHECK_FALSE(connection.wasAbandoned);

	CHECK(monitor.Snapshot().phase == QueryRunSnapshot::Phase::Finished);
	CHECK(monitor.Snapshot().rowsReceived == 5);
	CHECK(monitor.StartedResultSets() == result.resultSets);
}

TEST_CASE("Query executor: rows that arrived before a stop are kept")
{
	FakeConnection connection;
	connection.results = { 100 };
	connection.failAfterRows = 40;
	connection.error = DbError("Query execution was interrupted", DbError::kQueryInterrupted);
	connection.isStopRequested = true;
	const StatementResult result = QueryExecutor::Execute(connection, "SELECT id FROM big", 0);
	CHECK(result.wasCancelled);
	CHECK(result.errorMessage == "Execution cancelled.");
	REQUIRE(result.resultSets.size() == 1);
	CHECK(result.resultSets[0]->RowCount() == 40);
	CHECK(result.resultSets[0]->IsInterrupted());
	CHECK_FALSE(result.resultSets[0]->IsTruncated());
	CHECK(connection.finishCount == 1);
}

TEST_CASE("Query executor: a stop counts even when the server ends the rows without an error")
{
	FakeConnection connection;
	connection.isStopRequested = true;
	const StatementResult result = QueryExecutor::Execute(connection, "SELECT SLEEP(10)", 0);
	CHECK(result.wasCancelled);
	CHECK(result.resultSets[0]->IsInterrupted());

	// But a change that went through is reported as what it is
	connection.results = { -1 };
	const StatementResult change = QueryExecutor::Execute(connection, "UPDATE t SET a = 1", 0);
	CHECK(change.Succeeded());
	CHECK(change.rowsAffected == 3);
}

TEST_CASE("Query executor: errors are returned with the rows that arrived")
{
	FakeConnection connection;
	connection.failAfterRows = 2;
	StatementResult result = QueryExecutor::Execute(connection, "SELECT id FROM t", 0);
	CHECK_FALSE(result.Succeeded());
	CHECK_FALSE(result.wasCancelled);
	CHECK(result.errorMessage == "Lock wait timeout exceeded");
	CHECK(result.errorNumber == 1205);
	CHECK(result.resultSets[0]->RowCount() == 2);
	CHECK(result.resultSets[0]->IsInterrupted());

	// Out of memory: the rest is not wanted
	connection.isOutOfMemory = true;
	result = QueryExecutor::Execute(connection, "SELECT id FROM t", 0);
	CHECK_FALSE(result.Succeeded());
	CHECK(connection.wasAbandoned);

	// A lost connection is not a stop, even when Stop was pressed
	connection.startError = DbError("Lost connection to server during query", 2013);
	connection.isStopRequested = true;
	result = QueryExecutor::Execute(connection, "SELECT id FROM t", 0);
	CHECK_FALSE(result.wasCancelled);
	CHECK(result.errorNumber == 2013);
	CHECK_FALSE(result.executeTime.has_value());
	CHECK(result.resultSets.empty());
	CHECK(connection.finishCount == 3);
}

TEST_CASE("Query executor: the row limit")
{
	FakeConnection connection;
	connection.results = { 10, 10 };
	QueryRunMonitor monitor;
	StatementResult result = QueryExecutor::Execute(connection, "SELECT id FROM big", 4, &monitor);
	CHECK(result.Succeeded());
	REQUIRE(result.resultSets.size() == 1);
	CHECK(result.resultSets[0]->RowCount() == 4);
	CHECK(result.resultSets[0]->IsTruncated());
	CHECK_FALSE(result.resultSets[0]->IsInterrupted());
	CHECK(connection.wasAbandoned);
	CHECK(monitor.Snapshot().rowsReceived == 4);

	// Exactly as many rows as allowed is a complete result
	connection.results = { 4 };
	result = QueryExecutor::Execute(connection, "SELECT id FROM small", 4);
	CHECK(result.resultSets[0]->RowCount() == 4);
	CHECK_FALSE(result.resultSets[0]->IsTruncated());
	CHECK_FALSE(connection.wasAbandoned);

	// The statement's own LIMIT decides
	connection.results = { 10 };
	result = QueryExecutor::Execute(connection, "SELECT id FROM big LIMIT 10", 4);
	CHECK(result.resultSets[0]->RowCount() == 10);
	CHECK_FALSE(result.resultSets[0]->IsTruncated());
}

TEST_CASE("Query executor: several results, and results without rows")
{
	FakeConnection connection;
	connection.results = { 2, 0, -1 };
	const StatementResult result = QueryExecutor::Execute(connection, "CALL two_sets()", 0);
	CHECK(result.Succeeded());
	REQUIRE(result.resultSets.size() == 2);
	CHECK(result.resultSets[0]->RowCount() == 2);
	CHECK(result.resultSets[1]->RowCount() == 0);
	CHECK_FALSE(result.resultSets[1]->IsInterrupted());
	CHECK(result.rowsAffected == 3);
	CHECK(result.lastInsertId == 42);
}
