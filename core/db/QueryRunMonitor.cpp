#include "core/db/QueryRunMonitor.h"

#include <chrono>

namespace spyhop {

using Phase = QueryRunSnapshot::Phase;


QueryRunMonitor::QueryRunMonitor(std::function<Seconds()> elapsed)
	:
	fElapsed(std::move(elapsed))
{
	if (!fElapsed) {
		const auto started = std::chrono::steady_clock::now();
		fElapsed = [started] { return Seconds(std::chrono::steady_clock::now() - started); };
	}
}


void
QueryRunMonitor::MarkServerAnswered()
{
	const std::lock_guard lock(fMutex);
	if (!fExecuteTime)
		fExecuteTime = fElapsed();
}


void
QueryRunMonitor::BeginResultSet(std::shared_ptr<ResultSet> resultSet)
{
	MarkServerAnswered();
	const std::lock_guard lock(fMutex);
	fResultSets.push_back(std::move(resultSet));
	fPhase = Phase::ReceivingRows;
}


void
QueryRunMonitor::MarkFinished()
{
	const std::lock_guard lock(fMutex);
	fPhase = Phase::Finished;
}


void
QueryRunMonitor::SetExpectation(std::optional<RowExpectation> expectation)
{
	const std::lock_guard lock(fMutex);
	fExpectation = expectation;
}


std::vector<std::shared_ptr<ResultSet>>
QueryRunMonitor::StartedResultSets() const
{
	const std::lock_guard lock(fMutex);
	return fResultSets;
}


QueryRunSnapshot
QueryRunMonitor::Snapshot() const
{
	const std::lock_guard lock(fMutex);
	QueryRunSnapshot snapshot;
	snapshot.phase = fPhase;
	snapshot.elapsed = fElapsed();
	snapshot.executeTime = fExecuteTime;
	snapshot.expectation = fExpectation;

	// The result sets count their own rows; the last one is the one that is arriving
	for (const std::shared_ptr<ResultSet>& resultSet : fResultSets) {
		snapshot.currentSetRows = resultSet->RowCount();
		snapshot.rowsReceived += snapshot.currentSetRows;
		snapshot.bytesReceived += resultSet->ByteCount();
	}
	return snapshot;
}

} // namespace spyhop
