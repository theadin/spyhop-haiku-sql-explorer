#include "app/dump/ScriptJob.h"

#include "app/support/Worker.h"

namespace spyhop {

void
ScriptJob::Start(const ConnectionProfile& profile, const std::string& password, const std::optional<std::string>& schema,
	const std::shared_ptr<TaskQueue>& queue, std::function<void(DbSession&)> work,
	std::function<void(const std::optional<std::string>&)> done)
{
	RunInBackground([self = shared_from_this(), profile, password, schema, queue, work = std::move(work), done = std::move(done)] {
		std::optional<std::string> error;
		try {
			const auto session = std::make_shared<DbSession>(profile, password, schema);
			{
				const std::lock_guard lock(self->fMutex);
				self->fSession = session;
				if (self->fIsStopRequested)
					throw std::runtime_error("Stopped.");
			}
			work(*session);
		} catch (const std::exception& failure) {
			error = failure.what();
		}
		{
			const std::lock_guard lock(self->fMutex);
			self->fSession.reset();
		}
		queue->Post([done, error] { done(error); });
	});
}


void
ScriptJob::RequestStop()
{
	std::shared_ptr<DbSession> session;
	{
		const std::lock_guard lock(fMutex);
		if (fIsStopRequested)
			return;
		fIsStopRequested = true;
		session = fSession;
	}

	// It waits for the server
	if (session != nullptr)
		RunInBackground([session] { session->RequestStop(); });
}

} // namespace spyhop
