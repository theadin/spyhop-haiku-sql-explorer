#include "app/workspace/TabSession.h"

#include "app/connection/ServerConnection.h"
#include "core/db/DbError.h"
#include "core/db/ExpectedRows.h"
#include "core/sql/SqlIdentifier.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// How often a silent session is used, so no firewall forgets it
constexpr std::chrono::seconds kKeepAliveInterval(60);

// Longer statements are not examined for a row estimate, so a script with huge INSERTs loses no time
constexpr size_t kLongestSqlForEstimate = 20000;

// The server's number for "Unknown database"
constexpr unsigned int kUnknownSchema = 1049;

} // namespace


TabSession::TabSession(const std::shared_ptr<ServerConnection>& connection)
	:
	fConnection(connection)
{
}


std::shared_ptr<TabSession>
TabSession::Create(const std::shared_ptr<ServerConnection>& connection)
{
	const std::shared_ptr<TabSession> session(new TabSession(connection));

	// A session that turns out to be lost is dropped here; the next script opens a new one and says so
	const std::weak_ptr<TabSession> weak = session;
	session->fWorker.SetIdleJob(kKeepAliveInterval, [weak] {
		if (const auto self = weak.lock()) {
			if (const auto current = self->CurrentSession())
				current->Ping();
		}
	});
	return session;
}


void
TabSession::Run(const std::shared_ptr<TaskQueue>& queue, std::vector<SqlStatement> statements,
	const std::optional<std::string>& schema, int rowLimit, ScriptListener listener)
{
	fIsStopped = false;
	fWorker.Post([self = shared_from_this(), queue, statements = std::move(statements), schema, rowLimit,
			listener = std::move(listener)] { self->RunScript(queue, statements, schema, rowLimit, listener); });
}


void
TabSession::Stop()
{
	// A script that is still connecting looks at this before its first statement
	fIsStopped = true;

	// Telling the server takes a second connection, so it happens on a thread of its own
	RunInBackground([session = CurrentSession()] {
		if (session != nullptr)
			session->RequestStop();
	});
}


void
TabSession::Close()
{
	Stop();

	// Saying goodbye to the server can wait for the network, so the last pointer is not dropped on the window's thread
	std::shared_ptr<DbSession> session;
	{
		std::lock_guard lock(fMutex);
		session.swap(fSession);
	}
	RunInBackground([session = std::move(session)] {});
}


void
TabSession::RunScript(const std::shared_ptr<TaskQueue>& queue, const std::vector<SqlStatement>& statements,
	const std::optional<std::string>& schema, int rowLimit, const ScriptListener& listener)
{
	const auto note = [&](const std::string& message) {
		queue->Post([onNote = listener.onNote, message] { onNote(message); });
	};
	const auto finish = [&](const std::optional<std::string>& schemaNow, const std::optional<std::string>& error) {
		queue->Post([onFinished = listener.onFinished, schemaNow, error] { onFinished(schemaNow, error); });
	};

	// Connect, unless the session is still there
	std::shared_ptr<DbSession> session;
	try {
		session = PrepareSession(schema, note);
	} catch (const std::exception& error) {
		finish(schema, error.what());
		return;
	}

	for (size_t i = 0; i < statements.size() && !fIsStopped; i++) {
		// The window follows the statement through the monitor
		const int index = static_cast<int>(i);
		const auto monitor = std::make_shared<QueryRunMonitor>();
		queue->Post([onStarted = listener.onStatementStarted, index, monitor] { onStarted(index, monitor); });
		Estimate(monitor, statements[i].text, rowLimit, *session);

		const auto result = std::make_shared<StatementResult>(
			QueryExecutor::Execute(*session, statements[i].text, rowLimit, monitor.get()));
		queue->Post([onFinished = listener.onStatementFinished, index, result] { onFinished(index, result); });
		if (!result->Succeeded())
			break;
	}

	// A USE in the script may have changed the schema. When the connection is lost, the tab keeps the one it had.
	std::optional<std::string> schemaNow = schema;
	try {
		schemaNow = session->CurrentSchema();
	} catch (const std::exception&) {
	}
	finish(schemaNow, std::nullopt);
}


std::shared_ptr<DbSession>
TabSession::PrepareSession(const std::optional<std::string>& schema,
	const std::function<void(const std::string&)>& note)
{
	const auto useSchema = [&](DbSession& session) {
		// Without a schema in the tab the session keeps the one it has: SQL has no way to select none
		if (schema)
			session.Query("USE " + SqlIdentifier::Quote(*schema));
	};

	// The old session, when the server still answers on it
	const std::shared_ptr<DbSession> old = CurrentSession();
	if (old != nullptr && old->Ping()) {
		old->ResetStop();
		useSchema(*old);
		return old;
	}
	SetSession(nullptr);

	// A new one. The schema is selected afterwards, so a schema that was dropped is no reason to fail.
	const auto session = std::make_shared<DbSession>(fConnection->Profile(), fConnection->Password());
	try {
		useSchema(*session);
	} catch (const DbError& error) {
		if (error.Number() != kUnknownSchema)
			throw;
		note("Schema \"" + *schema + "\" no longer exists; connected without it.");
	}

	// A server can be set up to start sessions without auto-commit
	session->Query("SET autocommit = 1");
	SetSession(session);
	if (old != nullptr) {
		note("The connection had been closed (for example while idle); reconnected. SET variables and temporary tables of "
			"the old session are gone.");
	}
	return session;
}


void
TabSession::Estimate(const std::shared_ptr<QueryRunMonitor>& monitor, const std::string& sql, int rowLimit,
	DbSession& session)
{
	// What the text alone says
	if (sql.size() > kLongestSqlForEstimate)
		return;
	monitor->SetExpectation(ExpectedRows::Calculate(sql, rowLimit, std::nullopt));

	// For a SELECT of a whole table the server knows about how many rows it has. That is asked on the other connection, while
	// the statement already runs. An estimate is only nice to have, so errors are ignored.
	std::optional<ExpectedRows::WholeTable> table = ExpectedRows::FindWholeTable(sql);
	if (!table)
		return;
	try {
		if (!table->schema)
			table->schema = session.CurrentSchema();
	} catch (const std::exception&) {
		return;
	}
	if (!table->schema)
		return;
	fConnection->Post([monitor, sql, rowLimit, table = *table](ServerConnection& connection) {
		const std::optional<int64_t> rows
			= MetadataService(connection.Source()).GetTableRowEstimate(*table.schema, table.table);
		if (rows)
			monitor->SetExpectation(ExpectedRows::Calculate(sql, rowLimit, rows));
	});
}


std::shared_ptr<DbSession>
TabSession::CurrentSession() const
{
	std::lock_guard lock(fMutex);
	return fSession;
}


void
TabSession::SetSession(std::shared_ptr<DbSession> session)
{
	std::lock_guard lock(fMutex);
	fSession.swap(session);
}

} // namespace spyhop
