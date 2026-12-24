#include "app/connection/ServerConnection.h"

#include "app/AppServices.h"
#include "core/db/ServerVersion.h"

namespace spyhop {

namespace {

// How long the server may be silent while it answers a question about its schemas. Most answers come at once, so after the
// first limit the connection has probably died, and the question is asked again on a new one. The second limit is for a
// server that is really that slow.
constexpr std::chrono::seconds kFirstAnswerLimit(20);
constexpr std::chrono::seconds kAnswerLimit(120);

// After this time without an answer the connection is tested before it is used
constexpr std::chrono::seconds kTrustTime(5);

} // namespace


// #pragma mark - ReconnectingSource


ServerConnection::ReconnectingSource::ReconnectingSource(const ConnectionProfile& profile, const std::string& password)
	:
	fProfile(profile),
	fPassword(password)
{
	Connect();
}


QueryTable
ServerConnection::ReconnectingSource::Query(const std::string& sql, const std::vector<std::string>& parameters)
{
	const auto query = [&] {
		QueryTable table = fSession->Query(sql, parameters);
		fLastAnswer = std::chrono::steady_clock::now();
		return table;
	};
	CheckSession();
	try {
		fSession->SetAnswerLimit(kFirstAnswerLimit);
		return query();
	} catch (const DbError& error) {
		if (!error.IsConnectionLost())
			throw;
	}

	// The session is gone, for example because the server was restarted. Try once more with a new one.
	fSession.reset();
	Connect();
	try {
		fSession->SetAnswerLimit(kAnswerLimit);
		return query();
	} catch (const DbError& error) {
		// The next query opens a new session
		if (error.IsConnectionLost())
			fSession.reset();
		throw;
	}
}


void
ServerConnection::ReconnectingSource::Run(const std::string& statement)
{
	CheckSession();
	try {
		fSession->SetAnswerLimit(kAnswerLimit);
		fSession->Query(statement);
	} catch (const DbError& error) {
		// The next query opens a new session
		if (error.IsConnectionLost())
			fSession.reset();
		throw;
	}
}


void
ServerConnection::ReconnectingSource::KeepAlive()
{
	if (fSession == nullptr)
		return;
	if (fSession->Ping())
		fLastAnswer = std::chrono::steady_clock::now();
	else
		fSession.reset();
}


// Makes sure that there is a session, and that the server still answers on it
void
ServerConnection::ReconnectingSource::CheckSession()
{
	if (fSession != nullptr && std::chrono::steady_clock::now() - fLastAnswer > kTrustTime)
		KeepAlive();
	if (fSession == nullptr)
		Connect();
}


void
ServerConnection::ReconnectingSource::Connect()
{
	fSession = std::make_unique<DbSession>(fProfile, fPassword);
	fLastAnswer = std::chrono::steady_clock::now();
}


// #pragma mark - ServerConnection


ServerConnection::ServerConnection(const ConnectionProfile& profile, const std::string& password)
	:
	defaultSchema(profile.defaultSchema),
	fProfile(profile),
	fPassword(password),
	fSource(std::make_unique<ReconnectingSource>(profile, password)),
	fMetadata(std::make_unique<MetadataService>(*fSource))
{
	fServerVersion = fMetadata->GetServerVersion();
	fIsMariaDb = IsMariaDbVersion(fServerVersion);
	fCompletion = std::make_unique<SchemaCompletionCache>(*fMetadata, &AppServices::Get().schemaCache, profile.id,
		SchemaCacheStore::ServerKeyOf(profile.userName, profile.host, profile.port));
}


std::shared_ptr<ServerConnection>
ServerConnection::Open(const ConnectionProfile& profile, const std::string& password)
{
	const std::shared_ptr<ServerConnection> connection(new ServerConnection(profile, password));

	// The handlers must not keep the connection alive, because the connection owns them
	const std::weak_ptr<ServerConnection> weak = connection;
	connection->fCompletion->SetLoadRequestHandler([weak](const std::string& schema) {
		if (const auto self = weak.lock())
			self->Post([schema](ServerConnection& connection) { connection.Completion().LoadSchema(schema); });
	});
	connection->fCompletion->SetChangeHandler([weak] {
		// Writing at once is fine: a schema changes the names twice at most, and the file is small
		if (const auto self = weak.lock())
			self->Post([](ServerConnection& connection) { connection.Completion().SaveNow(); });
	});
	connection->fWorker.SetIdleJob(DbSession::kKeepAliveInterval, [weak] {
		if (const auto self = weak.lock())
			self->fSource->KeepAlive();
	});

	// The names of the last time are there at once; the server's answer replaces them
	connection->fCompletion->LoadFromDisk();
	connection->Post([](ServerConnection& connection) { connection.Completion().LoadSchemaNames(); });
	if (profile.defaultSchema)
		connection->fCompletion->RequestSchema(*profile.defaultSchema);
	return connection;
}


void
ServerConnection::Post(std::function<void(ServerConnection&)> job)
{
	fWorker.Post([self = shared_from_this(), job = std::move(job)] {
		try {
			job(*self);
		} catch (const std::exception&) {
			// Nobody waits for these jobs. What they load is asked for again the next time it is needed.
		}
	});
}


void
ServerConnection::RunOnce(const std::shared_ptr<TaskQueue>& queue, const std::string& statement,
	std::function<void(const std::optional<std::string>&)> done)
{
	fWorker.Post([self = shared_from_this(), queue, statement, done = std::move(done)] {
		std::optional<std::string> error;
		try {
			self->fSource->Run(statement);
		} catch (const std::exception& failure) {
			error = failure.what();
		}
		queue->Post([done, error] { done(error); });
	});
}


void
ServerConnection::RunChanges(const std::shared_ptr<TaskQueue>& queue, const std::vector<std::string>& statements,
	std::function<void(size_t, const std::optional<std::string>&)> done)
{
	RunInBackground([self = shared_from_this(), queue, statements, done = std::move(done)] {
		size_t doneCount = 0;
		std::optional<std::string> error;
		try {
			DbSession session(self->fProfile, self->fPassword);
			session.Query("SET autocommit = 1");
			for (const std::string& statement : statements) {
				session.Query(statement);
				doneCount++;
			}
		} catch (const std::exception& failure) {
			error = failure.what();
		}
		queue->Post([done, doneCount, error] { done(doneCount, error); });
	});
}

} // namespace spyhop
