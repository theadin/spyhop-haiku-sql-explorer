#include "app/workspace/TabSession.h"

#include "app/connection/ServerConnection.h"
#include "core/db/DbError.h"
#include "core/db/ExpectedRows.h"
#include "core/sql/SelectAnalyzer.h"
#include "core/sql/SqlIdentifier.h"
#include "core/sql/TransactionStatement.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// How often a silent session is used, so no firewall forgets it
constexpr std::chrono::seconds kKeepAliveInterval(60);

// Longer statements are not examined for a row estimate, so a script with huge INSERTs loses no time
constexpr size_t kLongestSqlForEstimate = 20000;

// The server's number for "Unknown database"
constexpr unsigned int kUnknownSchema = 1049;


// Asks the session for what the window has to know after a statement. Most statements need no question.
StatementEffects
FindEffects(DbSession& session, const StatementResult& result)
{
	StatementEffects effects;
	try {
		if (result.resultSets.size() == 1) {
			const SelectAnalysis analysis = SelectAnalyzer::Analyze(result.sql);
			if (analysis.IsEditable())
				effects.schema = session.CurrentSchema();
		}
		if (TransactionStatement::Classify(result.sql) == TransactionStatement::Effect::SetsAutocommit)
			effects.isAutoCommit = session.Query("SELECT @@session.autocommit AS mode").Text(0, "mode") == "1";
	} catch (const std::exception&) {
		// A connection that is lost here is noticed by the next statement
	}
	return effects;
}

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
	const SessionSettings& settings, int rowLimit, ScriptListener listener)
{
	fIsStopped = false;
	fWorker.Post([self = shared_from_this(), queue, statements = std::move(statements), settings, rowLimit,
			listener = std::move(listener)] { self->RunScript(queue, statements, settings, rowLimit, listener); });
}


void
TabSession::Perform(const std::shared_ptr<TaskQueue>& queue, const SessionSettings& settings, ScriptListener listener,
	std::function<void(DbSession&)> job, std::function<void(const std::optional<SessionFailure>&)> done)
{
	fWorker.Post([self = shared_from_this(), queue, settings, listener = std::move(listener), job = std::move(job),
			done = std::move(done)] {
		std::optional<SessionFailure> failure;
		try {
			job(*self->PrepareSession(queue, settings, listener));
		} catch (const DbError& error) {
			failure = SessionFailure{ error.what(), error.Number(), error.IsConnectionLost() };
		} catch (const std::exception& error) {
			failure = SessionFailure{ error.what() };
		}
		queue->Post([done, failure] { done(failure); });
	});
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
	const SessionSettings& settings, int rowLimit, const ScriptListener& listener)
{
	const auto finish = [&](const std::optional<std::string>& schemaNow, const std::optional<std::string>& error) {
		queue->Post([onFinished = listener.onFinished, schemaNow, error] { onFinished(schemaNow, error); });
	};

	// Connect, unless the session is still there
	std::shared_ptr<DbSession> session;
	try {
		session = PrepareSession(queue, settings, listener);
	} catch (const std::exception& error) {
		finish(settings.schema, error.what());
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
		const StatementEffects effects = result->Succeeded() ? FindEffects(*session, *result) : StatementEffects();
		queue->Post([onFinished = listener.onStatementFinished, index, result, effects] {
			onFinished(index, result, effects);
		});
		if (!result->Succeeded())
			break;
	}

	// A USE in the script may have changed the schema. When the connection is lost, the tab keeps the one it had.
	std::optional<std::string> schemaNow = settings.schema;
	try {
		schemaNow = session->CurrentSchema();
	} catch (const std::exception&) {
	}
	finish(schemaNow, std::nullopt);
}


std::shared_ptr<DbSession>
TabSession::PrepareSession(const std::shared_ptr<TaskQueue>& queue, const SessionSettings& settings,
	const ScriptListener& listener)
{
	const std::optional<std::string>& schema = settings.schema;
	const auto note = [&](const std::string& message) {
		queue->Post([onNote = listener.onNote, message] { onNote(message); });
	};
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

	// The server has undone what was not committed. The rest of a transaction must not run without its beginning.
	if (old != nullptr && settings.hasOpenTransaction) {
		queue->Post(listener.onSessionLost);
		throw std::runtime_error("The connection had been closed (for example while idle), so the server has undone the "
			"uncommitted changes of this tab. Nothing was run now.");
	}

	// A new one. The schema is selected afterwards, so a schema that was dropped is no reason to fail.
	const auto session = std::make_shared<DbSession>(fConnection->Profile(), fConnection->Password());
	try {
		useSchema(*session);
	} catch (const DbError& error) {
		if (error.Number() != kUnknownSchema)
			throw;
		note("Schema \"" + *schema + "\" no longer exists; connected without it.");
	}

	// The mode of the tab. A server can be set up to start sessions without auto-commit.
	session->Query(settings.isAutoCommit ? "SET autocommit = 1" : "SET autocommit = 0");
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
