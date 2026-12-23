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

// What a running script reports. Everything is called on the window's thread, in this order: onNote at any time,
// onStatementStarted and onStatementFinished for each statement, and onFinished once at the end.
struct ScriptListener {
	// For the output log: "The connection had been closed; reconnected."
	std::function<void(const std::string& message)> onNote;

	std::function<void(int index, const std::shared_ptr<QueryRunMonitor>& monitor)> onStatementStarted;
	std::function<void(int index, const std::shared_ptr<StatementResult>& result)> onStatementFinished;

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
		const std::optional<std::string>& schema, int rowLimit, ScriptListener listener);

	// Stops the running script. The rows that arrived stay. It returns at once; onFinished follows when the server has
	// stopped.
	void Stop();

	// Ends the session, and with it a script that is running. Must be called before the tab is deleted.
	void Close();

private:
	explicit TabSession(const std::shared_ptr<ServerConnection>& connection);

	void RunScript(const std::shared_ptr<TaskQueue>& queue, const std::vector<SqlStatement>& statements,
		const std::optional<std::string>& schema, int rowLimit, const ScriptListener& listener);
	std::shared_ptr<DbSession> PrepareSession(const std::optional<std::string>& schema,
		const std::function<void(const std::string&)>& note);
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
