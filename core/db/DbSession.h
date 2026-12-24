#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/db/QueryExecutor.h"
#include "core/db/QueryTable.h"
#include "core/db/ServerWait.h"
#include "core/edit/EditStatement.h"
#include "core/model/ConnectionProfile.h"

// The driver's own types, so its header is only needed in the .cpp file
struct st_mysql;
struct st_mysql_res;
struct st_mysql_stmt;

namespace spyhop {

// One connection to a MySQL or MariaDB server, which is one session there: with its own default schema, variables and
// temporary tables. It uses MariaDB Connector/C.
//
// Threads: a session belongs to one worker thread. Only RequestStop, ResetStop and IsStopRequested can be called from
// another one.
class DbSession : public StatementConnection, public QuerySource {
public:
	// How often a silent session should be used, so no firewall forgets it
	static constexpr std::chrono::seconds kKeepAliveInterval{ 30 };

	// Where the driver finds its login plugins. MySQL 8 needs one of them (caching_sha2_password). Call it once, before the
	// first connection. Without it the driver looks in the folder it was built for.
	static void SetPluginDirectory(const std::string& directory);

	// Connects, and throws DbError when that fails. When the profile requires SSL, an unencrypted connection is a failure.
	// The schema replaces the default schema of the profile.
	explicit DbSession(const ConnectionProfile& profile, const std::string& password,
		const std::optional<std::string>& schema = std::nullopt);
	~DbSession() override;

	DbSession(const DbSession&) = delete;
	DbSession& operator=(const DbSession&) = delete;

	// The name of the encryption in use, or empty when the connection is not encrypted
	std::string Cipher() const;

	// ---- The app's own queries ----

	// How long the server may be silent while it answers Query. Without a limit, which is the default, a query on a
	// connection that has died waits until RequestStop is called.
	void SetAnswerLimit(std::chrono::seconds limit) { fAnswerLimit = limit; }

	// Reads the whole result into memory. Must not be called between Start and Finish.
	QueryTable Query(const std::string& sql, const std::vector<std::string>& parameters = {}) override;

	// Runs one statement that returns no rows and gives the number of affected rows. Every "?" in it stands for a parameter.
	// Rows of a statement that does return some are thrown away.
	int64_t Execute(const std::string& sql, const std::vector<SqlParameter>& parameters = {});

	// The session's default schema; empty when there is none
	std::optional<std::string> CurrentSchema();

	// Tells the server that the session is still in use. False when the connection is lost, or when no answer comes within
	// ten seconds. Firewalls drop connections that are silent for a while, and Haiku has no setting for TCP keepalive, so
	// the worker calls this every kKeepAliveInterval while it has nothing to do.
	bool Ping();

	// ---- The user's statements, for QueryExecutor ----

	void Start(const std::string& sql) override;
	const std::vector<ResultColumn>& Columns() const override { return fColumns; }
	bool ReadRow(std::vector<CellValue>& values) override;
	bool NextResult() override;
	int64_t RowsAffected() const override { return fRowsAffected; }
	uint64_t LastInsertId() const override { return fLastInsertId; }
	void Finish(bool abandon) noexcept override;

	// ---- Stop, from any thread ----

	// Stops the running statement with KILL QUERY, and every statement that is started before ResetStop is called. It opens
	// a second connection for that and waits for the server, so do not call it on a window's thread. Empty when it worked,
	// otherwise the reason why the statement may still be running. When the server cannot be reached, or says nothing for
	// half a minute after the stop, the session gives up and its connection is lost.
	std::optional<std::string> RequestStop();

	// Call this before the first statement of a new script
	void ResetStop();
	bool IsStopRequested() const override { return fIsStopRequested; }

private:
	struct ConnectionCloser {
		void operator()(st_mysql* connection) const;
	};
	struct ResultFreer {
		void operator()(st_mysql_res* result) const;
	};
	using Connection = std::unique_ptr<st_mysql, ConnectionCloser>;
	using Result = std::unique_ptr<st_mysql_res, ResultFreer>;

	Connection Open(const std::optional<std::string>& schema) const;
	void UseResult(const ServerWait::Scope& wait);
	QueryTable QueryText(const std::string& sql);
	QueryTable QueryPrepared(const std::string& sql, const std::vector<std::string>& parameters);
	void KillStatement();
	[[noreturn]] void Fail(st_mysql* connection, const ServerWait::Scope& wait) const;
	[[noreturn]] void Fail(st_mysql_stmt* statement, const ServerWait::Scope& wait) const;
	[[noreturn]] void Fail(const char* message, unsigned int number, const ServerWait::Scope& wait) const;

	const ConnectionProfile fProfile;
	const std::string fPassword;
	ServerWait::Signals fSignals;
	std::optional<std::chrono::seconds> fAnswerLimit;
	Connection fConnection;
	bool fIsEncrypted = false;

	// The statement between Start and Finish. fResult must be freed before the connection is closed, so it comes after it.
	Result fResult;
	std::vector<ResultColumn> fColumns;
	int64_t fRowsAffected = -1;
	uint64_t fLastInsertId = 0;

	std::atomic<bool> fIsStopRequested{ false };

	// Guards the two fields below. It is held while a KILL QUERY is on its way, and Finish needs it too, so a kill can
	// never hit the statement that comes after the one it was meant for.
	std::mutex fStopMutex;
	bool fIsRunning = false;
	bool fWasKilled = false;
};

} // namespace spyhop
