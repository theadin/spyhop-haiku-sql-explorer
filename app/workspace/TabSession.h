#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "app/support/TaskQueue.h"
#include "app/support/Worker.h"
#include "core/db/DbSession.h"
#include "core/db/QueryRunMonitor.h"
#include "core/model/StatementResult.h"
#include "core/sql/SqlStatementSplitter.h"

namespace spyhop {

class ServerConnection;

// What the window knows about a tab's session
struct SessionSettings {
	std::optional<std::string> schema;

	// Each statement is committed on its own
	bool isAutoCommit = true;

	// Something would be lost with the session: changes that wait for COMMIT, or a transaction the user has started
	bool hasOpenTransaction = false;
};


// What a statement left behind in the session, as far as it had to be asked for
struct StatementEffects {
	// The default schema when the statement ran, for a SELECT whose rows might be edited
	std::optional<std::string> schema;

	// The commit mode after a statement that changed it
	std::optional<bool> isAutoCommit;
};


// Why something did not work
struct SessionFailure {
	std::string message;
	unsigned int errorNumber = 0;
	bool isConnectionLost = false;
};


// What a running script reports. Everything is called on the window's thread, in this order: onNote and
// onSessionLost at any time,
// onStatementStarted and onStatementFinished for each statement, and onFinished once at the end.
struct ScriptListener {
	// For the output log: "The connection had been closed; reconnected."
	std::function<void(const std::string& message)> onNote;

	// The old session was gone, and with it everything that was not committed. When there was such a thing, nothing runs.
	std::function<void()> onSessionLost;

	std::function<void(int index, const std::shared_ptr<QueryRunMonitor>& monitor)> onStatementStarted;
	std::function<void(int index, const std::shared_ptr<StatementResult>& result, const StatementEffects& effects)>
		onStatementFinished;

	// The default schema the session has now (a USE may have changed it). The error is set when the script could not start,
	// typically because the server cannot be reached.
	std::function<void(const std::optional<std::string>& schema, const std::optional<std::string>& error)> onFinished;
};


// The server session of one SQL tab, with its own thread. The session is opened when the first script runs, and again when
// it was lost meanwhile. SET variables and temporary tables live as long as the session.
class TabSession : public std::enable_shared_from_this<TabSession> {
public:
	static std::shared_ptr<TabSession> Create(const std::shared_ptr<ServerConnection>& connection);

	// Runs the statements in order and stops at the first error. Only one script can run at a time.
	void Run(const std::shared_ptr<TaskQueue>& queue, std::vector<SqlStatement> statements,
		const SessionSettings& settings, int rowLimit, ScriptListener listener);

	// Runs something else on the session, such as COMMIT, when no script is running. Only onNote and onSessionLost of the
	// listener are used. done is called with the reason when it did not work.
	void Perform(const std::shared_ptr<TaskQueue>& queue, const SessionSettings& settings, ScriptListener listener,
		std::function<void(DbSession&)> job, std::function<void(const std::optional<SessionFailure>&)> done);

	// False while no session was opened yet
	bool IsOpen() const { return CurrentSession() != nullptr; }

	// Stops the running script. The rows that arrived stay. It returns at once; onFinished follows when the server has
	// stopped.
	void Stop();

	// Ends the session, and with it a script that is running. Must be called before the tab is deleted.
	void Close();

private:
	explicit TabSession(const std::shared_ptr<ServerConnection>& connection);

	void RunScript(const std::shared_ptr<TaskQueue>& queue, const std::vector<SqlStatement>& statements,
		const SessionSettings& settings, int rowLimit, const ScriptListener& listener);
	std::shared_ptr<DbSession> PrepareSession(const std::shared_ptr<TaskQueue>& queue, const SessionSettings& settings,
		const ScriptListener& listener);
	void Estimate(const std::shared_ptr<QueryRunMonitor>& monitor, const std::string& sql, int rowLimit,
		DbSession& session);

	std::shared_ptr<DbSession> CurrentSession() const;
	void SetSession(std::shared_ptr<DbSession> session);

	const std::shared_ptr<ServerConnection> fConnection;

	// The user pressed Stop, or closed the tab
	std::atomic<bool> fIsStopped{ false };

	// Guards the pointer: Stop needs the session from another thread
	mutable std::mutex fMutex;
	std::shared_ptr<DbSession> fSession;

	// Last, so its jobs are dropped before what they use is deleted
	Worker fWorker;
};

} // namespace spyhop
