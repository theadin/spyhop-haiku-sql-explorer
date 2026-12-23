#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/model/StatementResult.h"

namespace spyhop {

// One statement that waits for COMMIT
struct PendingStatement {
	std::string sql;
	// -1 when it is not known
	int64_t rowsAffected = -1;
	std::chrono::system_clock::time_point time;
	// It came from the results grid, not from the editor
	bool isGridEdit = false;
};


// The transaction of an SQL tab's session: the commit mode, and what waits for COMMIT. The app keeps count itself, because
// the servers do not report it.
class TransactionState {
public:
	// Something the user should be told after a statement
	enum class Note {
		None,
		ImplicitlyCommitted,	// the statement committed the changes that were waiting
		RolledBackByDeadlock
	};

	// The count stays exact beyond this many statements, but their text is not kept
	static constexpr size_t kMaxKeptStatements = 1000;

	// Longer statements are cut
	static constexpr size_t kMaxKeptLength = 20000;

	explicit TransactionState(bool isAutoCommit = true) : fIsAutoCommit(isAutoCommit) {}

	// True when each statement is committed on its own
	bool IsAutoCommit() const { return fIsAutoCommit; }

	// True after START TRANSACTION, until it ends
	bool IsExplicit() const { return fIsExplicit; }

	// True when statements are not committed on their own, so Commit and Rollback make sense
	bool IsActive() const { return !fIsAutoCommit || fIsExplicit; }

	// How many statements that may have changed data wait for COMMIT
	int PendingCount() const { return fPendingCount; }
	bool HasPending() const { return fPendingCount > 0; }

	// The oldest first; at most kMaxKeptStatements
	const std::vector<PendingStatement>& Pending() const { return fPending; }

	// ---- What happened ----

	// The mode was changed. Turning auto-commit on commits what was open, on both servers.
	void SetAutoCommit(bool isAutoCommit);

	Note StatementSucceeded(const std::string& sql, int64_t rowsAffected = -1);

	// A deadlock undoes the whole transaction; any other error only the statement itself
	Note StatementFailed(unsigned int errorNumber);

	// Edits from the results grid ran inside the transaction
	void EditsApplied(const std::vector<StatementResult>& statements);

	// COMMIT or ROLLBACK ran
	void Ended() { Clear(); }

	// The session is gone, and the server undid what was open. True when that lost something: changes, or a transaction the
	// user believes to be in. The mode stays, because the tab sets it again on the next session.
	bool SessionLost();

private:
	void AddPending(const std::string& sql, int64_t rowsAffected, bool isGridEdit);
	void Clear();

	bool fIsAutoCommit;
	bool fIsExplicit = false;
	int fPendingCount = 0;
	std::vector<PendingStatement> fPending;
};


// The text of the window that shows what waits for COMMIT: the statements, each below a comment with its number, time,
// origin and rows. It is still a script that could be run. The times are written by the given function, "14:02:17".
std::string FormatPending(const TransactionState& state,
	const std::function<std::string(std::chrono::system_clock::time_point)>& timeText);

} // namespace spyhop
