#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/support/TaskQueue.h"
#include "app/support/Worker.h"
#include "core/completion/SchemaCompletionCache.h"
#include "core/db/DbError.h"
#include "core/db/DbSession.h"
#include "core/db/MetadataService.h"
#include "core/model/ConnectionProfile.h"

namespace spyhop {

// An open connection as the user sees it: the server, the login, and the names of its schemas and tables. It has one
// session of its own for reading metadata; every SQL tab opens another one (see TabSession).
class ServerConnection : public std::enable_shared_from_this<ServerConnection> {
public:
	// Connects and reads the server's version. It waits for the server, so call it on a worker's thread. Throws DbError.
	static std::shared_ptr<ServerConnection> Open(const ConnectionProfile& profile, const std::string& password);

	// The profile is a copy: changes to the saved connection count from the next time it is opened. Only the default
	// schema follows the user, and it is used on the window's thread only.
	const ConnectionProfile& Profile() const { return fProfile; }
	const std::string& Password() const { return fPassword; }
	std::optional<std::string> defaultSchema;

	const std::string& ServerVersion() const { return fServerVersion; }
	bool IsMariaDb() const { return fIsMariaDb; }

	// The names for autocomplete and the navigator
	SchemaCompletionCache& Completion() { return *fCompletion; }

	// Runs a question on the metadata thread and gives the answer to the window. A lost connection is opened again.
	// Exactly one of the two functions is called, unless the view of the queue is gone.
	template<typename Answer>
	void
	Ask(const std::shared_ptr<TaskQueue>& queue, std::function<Answer(MetadataService&)> question,
		std::function<void(Answer)> done, std::function<void(const std::string& error)> failed)
	{
		fWorker.Post([self = shared_from_this(), queue, question, done, failed] {
			try {
				// The answer can be a type that is slow to copy, so it is passed on by a pointer
				auto answer = std::make_shared<Answer>(question(*self->fMetadata));
				queue->Post([done, answer] { done(std::move(*answer)); });
			} catch (const std::exception& error) {
				queue->Post([failed, message = std::string(error.what())] { failed(message); });
			}
		});
	}

	// Runs something on the metadata thread that has no answer. Errors are ignored.
	void Post(std::function<void(ServerConnection&)> job);

	// Runs statements that change something, one after another, and stops at the first error. They get a connection of their
	// own: the metadata session repeats a query when the connection was lost, which must never happen to a change.
	// done receives the number of statements that worked, and the error of the one that did not.
	void RunChanges(const std::shared_ptr<TaskQueue>& queue, const std::vector<std::string>& statements,
		std::function<void(size_t doneCount, const std::optional<std::string>& error)> done);

	// Runs one statement that changes something on the metadata session, for when no new connection may be possible. It is
	// not repeated when the connection is lost. done receives the error, if there was one.
	void RunOnce(const std::shared_ptr<TaskQueue>& queue, const std::string& statement,
		std::function<void(const std::optional<std::string>& error)> done);

	// The source of the metadata thread's own queries, for services other than MetadataService. Only for that thread.
	QuerySource& Source() { return *fSource; }

private:
	// Opens the session again when it was lost. The queries of this session only read, so repeating one is safe. A session
	// that was silent for a while is tested first, because a connection can die without any sign.
	class ReconnectingSource : public QuerySource {
	public:
		ReconnectingSource(const ConnectionProfile& profile, const std::string& password);

		QueryTable Query(const std::string& sql, const std::vector<std::string>& parameters) override;

		// Does not repeat the statement
		void Run(const std::string& statement);
		void KeepAlive();

	private:
		void Connect();
		void CheckSession();

		const ConnectionProfile fProfile;
		const std::string fPassword;
		std::unique_ptr<DbSession> fSession;
		std::chrono::steady_clock::time_point fLastAnswer;
	};

	ServerConnection(const ConnectionProfile& profile, const std::string& password);

	const ConnectionProfile fProfile;
	const std::string fPassword;
	std::string fServerVersion;
	bool fIsMariaDb = false;

	std::unique_ptr<ReconnectingSource> fSource;
	std::unique_ptr<MetadataService> fMetadata;
	std::unique_ptr<SchemaCompletionCache> fCompletion;

	// Last, so its jobs are dropped before what they use is deleted
	Worker fWorker;
};

} // namespace spyhop
