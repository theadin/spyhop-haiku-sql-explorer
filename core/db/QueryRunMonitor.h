#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "core/db/ExpectedRows.h"
#include "core/model/ResultSet.h"
#include "core/model/StatementResult.h"

namespace spyhop {

// The state of a running statement at one moment
struct QueryRunSnapshot {
	enum class Phase {
		WaitingForServer,	// the server is still working on the statement
		ReceivingRows,
		Finished			// successfully, with an error, or stopped
	};

	Phase phase = Phase::WaitingForServer;

	// Time since the statement was sent
	Seconds elapsed{ 0 };

	// Time until the server started answering; empty while it has not
	std::optional<Seconds> executeTime;

	// Rows and bytes read so far, over all result sets
	int64_t rowsReceived = 0;
	uint64_t bytesReceived = 0;

	// Rows read so far of the result set that is arriving now; the expectation is about this one
	int64_t currentSetRows = 0;
	std::optional<RowExpectation> expectation;
};


// Follows one running statement. The worker thread that reads the rows writes to it, and the screen looks at it a few
// times per second. Reading never waits for the screen, so a slow screen cannot hold up the server.
class QueryRunMonitor {
public:
	// Gives the time since the statement was sent. Without it a clock that starts now is used.
	explicit QueryRunMonitor(std::function<Seconds()> elapsed = nullptr);

	// ---- Worker thread ----

	void MarkServerAnswered();

	// The columns of a result set are known and its rows follow
	void BeginResultSet(std::shared_ptr<ResultSet> resultSet);
	void MarkFinished();

	// ---- Any thread ----

	// Can be set after the rows started, because the table's row count is read beside the statement
	void SetExpectation(std::optional<RowExpectation> expectation);

	// The result sets that started arriving so far, in order
	std::vector<std::shared_ptr<ResultSet>> StartedResultSets() const;

	QueryRunSnapshot Snapshot() const;

private:
	std::function<Seconds()> fElapsed;

	mutable std::mutex fMutex;
	QueryRunSnapshot::Phase fPhase = QueryRunSnapshot::Phase::WaitingForServer;
	std::optional<Seconds> fExecuteTime;
	std::vector<std::shared_ptr<ResultSet>> fResultSets;
	std::optional<RowExpectation> fExpectation;
};

} // namespace spyhop
