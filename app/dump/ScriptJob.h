#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "app/support/TaskQueue.h"
#include "core/db/DbSession.h"

namespace spyhop {

// A long job with a database session of its own on a thread of its own, which the user can stop: an export or an import.
// Hold it by a shared pointer; the job goes on when nobody holds it any more, unless it is stopped first.
class ScriptJob : public std::enable_shared_from_this<ScriptJob> {
public:
	// Opens the session and runs the work. done gets the error, if there was one; it is called on the queue's window, unless
	// that is gone.
	void Start(const ConnectionProfile& profile, const std::string& password, const std::optional<std::string>& schema,
		const std::shared_ptr<TaskQueue>& queue, std::function<void(DbSession& session)> work,
		std::function<void(const std::optional<std::string>& error)> done);

	// Returns at once. Also stops a job that is still connecting.
	void RequestStop();

private:
	std::mutex fMutex;
	std::shared_ptr<DbSession> fSession;
	bool fIsStopRequested = false;
};

} // namespace spyhop
