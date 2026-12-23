// dbprobe - Phase 0 go/no-go test for the database driver (MariaDB Connector/C).
//
// Runs the driver features Spyhop depends on against one server and prints PASS, FAIL or SKIP for each.
// Run it once against a MySQL server and once against a MariaDB server.
//
// The connection comes from environment variables, so the password never shows up in the process list:
//   PROBE_HOST, PROBE_PORT, PROBE_USER, PROBE_PASSWORD
//   PROBE_SCHEMA   optional: an existing TEST schema. Only then is the CALL check run, because it has to
//                  create (and afterwards drop) a small stored procedure there.
//
// The exit code is 0 only when nothing failed.

#include <mysql.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

namespace {

// Server error number for "Query execution was interrupted" (the result of KILL QUERY)
constexpr unsigned int kErrorQueryInterrupted = 1317;

// Client error number for "the login plugin file could not be loaded"
constexpr unsigned int kErrorAuthPluginCannotLoad = 2059;

// How many checks ended in each way, for the summary and the exit code
int gPassed = 0;
int gFailed = 0;
int gSkipped = 0;

// Closes a connection automatically when it goes out of scope
struct ConnectionCloser {
	void operator()(MYSQL* connection) const { mysql_close(connection); }
};
using Connection = std::unique_ptr<MYSQL, ConnectionCloser>;

// Frees a result set automatically when it goes out of scope
struct ResultFreer {
	void operator()(MYSQL_RES* result) const { mysql_free_result(result); }
};
using Result = std::unique_ptr<MYSQL_RES, ResultFreer>;

// Where to connect
struct Target {
	std::string host;
	unsigned int port = 3306;
	std::string user;
	std::string password;
	std::string schema;
};

// How to connect
enum class Transport {
	Plain,
	Tls,
	Compressed
};


void
Pass(const char* check, const std::string& detail)
{
	gPassed++;
	std::printf("PASS  %-22s %s\n", check, detail.c_str());
}


void
Fail(const char* check, const std::string& detail)
{
	gFailed++;
	std::printf("FAIL  %-22s %s\n", check, detail.c_str());
}


void
Skip(const char* check, const std::string& detail)
{
	gSkipped++;
	std::printf("SKIP  %-22s %s\n", check, detail.c_str());
}


// Text of the connection's last error, with its number
std::string
LastError(MYSQL* connection)
{
	return "error " + std::to_string(mysql_errno(connection)) + ": " + mysql_error(connection);
}


// Value of an environment variable, or the fallback when it is not set
std::string
EnvironmentValue(const char* name, const char* fallback)
{
	const char* value = std::getenv(name);
	return value != nullptr ? value : fallback;
}


// Opens a connection. Returns null and fills errorText when it fails.
Connection
Connect(const Target& target, Transport transport, std::string& errorText)
{
	Connection connection(mysql_init(nullptr));
	if (connection == nullptr) {
		errorText = "mysql_init returned null (out of memory)";
		return nullptr;
	}

	// Do not wait forever for a server that does not answer
	unsigned int timeoutSeconds = 10;
	mysql_options(connection.get(), MYSQL_OPT_CONNECT_TIMEOUT, &timeoutSeconds);

	// Connector/C 3.4 checks the server certificate by default. Test servers have self-signed certificates,
	// so this probe turns the check off. The real app must offer it as a choice per connection.
	my_bool verifyCertificate = 0;
	mysql_options(connection.get(), MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &verifyCertificate);

	// Encrypt only for the TLS check
	my_bool enforceTls = transport == Transport::Tls ? 1 : 0;
	mysql_options(connection.get(), MYSQL_OPT_SSL_ENFORCE, &enforceTls);

	if (transport == Transport::Compressed)
		mysql_options(connection.get(), MYSQL_OPT_COMPRESS, nullptr);

	const char* schema = target.schema.empty() ? nullptr : target.schema.c_str();

	// CLIENT_MULTI_RESULTS is needed for a CALL that returns result sets
	MYSQL* connected = mysql_real_connect(connection.get(), target.host.c_str(), target.user.c_str(),
		target.password.c_str(), schema, target.port, nullptr, CLIENT_MULTI_RESULTS);
	if (connected == nullptr) {
		errorText = LastError(connection.get());

		// The MySQL 8+ login (caching_sha2_password) is a separate plugin file, so say where to look for it
		if (mysql_errno(connection.get()) == kErrorAuthPluginCannotLoad)
			errorText += "  [set MARIADB_PLUGIN_DIR to the folder holding caching_sha2_password.so]";
		return nullptr;
	}

	return connection;
}


// Runs a statement and returns one column of its first row. Returns false when it fails or has no row.
bool
QueryFirstValue(MYSQL* connection, const char* sql, unsigned int column, std::string& value)
{
	if (mysql_query(connection, sql) != 0)
		return false;

	Result result(mysql_store_result(connection));
	if (result == nullptr || column >= mysql_num_fields(result.get()))
		return false;

	MYSQL_ROW row = mysql_fetch_row(result.get());
	if (row == nullptr)
		return false;

	value = row[column] != nullptr ? row[column] : "NULL";
	return true;
}


// A SELECT returning 10^digits rows. It uses only cross joins, because a recursive query would run into the
// recursion limits of the two servers, and those limits have different names.
std::string
ManyRowsQuery(int digits)
{
	const std::string tenRows = "(SELECT 0 AS n UNION ALL SELECT 1 UNION ALL SELECT 2 UNION ALL SELECT 3 "
		"UNION ALL SELECT 4 UNION ALL SELECT 5 UNION ALL SELECT 6 UNION ALL SELECT 7 UNION ALL SELECT 8 "
		"UNION ALL SELECT 9)";

	std::string sql = "SELECT d0.n, 'some text to give the row a realistic size' AS filler FROM "
		+ tenRows + " AS d0";
	for (int digit = 1; digit < digits; digit++)
		sql += " CROSS JOIN " + tenRows + " AS d" + std::to_string(digit);
	return sql;
}


// Connects without encryption and reads the server version
void
CheckPlainConnection(const Target& target)
{
	std::string errorText;
	Connection connection = Connect(target, Transport::Plain, errorText);
	if (connection == nullptr) {
		Fail("connect plain", errorText);
		return;
	}

	std::string version;
	if (!QueryFirstValue(connection.get(), "SELECT VERSION()", 0, version)) {
		Fail("connect plain", LastError(connection.get()));
		return;
	}

	// The same test Spyhop uses to tell the two servers apart
	const bool isMariaDb = version.find("MariaDB") != std::string::npos;
	Pass("connect plain", version + (isMariaDb ? " (MariaDB)" : " (MySQL)"));
}


// Connects with TLS and makes sure the connection really is encrypted
void
CheckTlsConnection(const Target& target)
{
	std::string errorText;
	Connection connection = Connect(target, Transport::Tls, errorText);
	if (connection == nullptr) {
		Fail("connect TLS", errorText);
		return;
	}

	const char* cipher = mysql_get_ssl_cipher(connection.get());
	if (cipher == nullptr)
		Fail("connect TLS", "connected, but the connection is not encrypted");
	else
		Pass("connect TLS", std::string("cipher ") + cipher);
}


// Connects with compression and asks the server whether it is really on
void
CheckCompressedConnection(const Target& target)
{
	std::string errorText;
	Connection connection = Connect(target, Transport::Compressed, errorText);
	if (connection == nullptr) {
		Fail("connect compressed", errorText);
		return;
	}

	// The value is in the second column. A server that no longer reports this status cannot confirm it.
	std::string compression;
	if (!QueryFirstValue(connection.get(), "SHOW SESSION STATUS LIKE 'Compression'", 1, compression))
		Skip("connect compressed", "connected, but this server does not report whether compression is on");
	else if (compression == "ON")
		Pass("connect compressed", "server reports Compression = ON");
	else
		Fail("connect compressed", "connected, but the server reports Compression = " + compression);
}


// Streams 100,000 rows without buffering the whole result first
void
CheckStreaming(const Target& target)
{
	std::string errorText;
	Connection connection = Connect(target, Transport::Plain, errorText);
	if (connection == nullptr) {
		Fail("stream 100k rows", errorText);
		return;
	}

	const auto started = std::chrono::steady_clock::now();
	if (mysql_query(connection.get(), ManyRowsQuery(5).c_str()) != 0) {
		Fail("stream 100k rows", LastError(connection.get()));
		return;
	}

	Result result(mysql_use_result(connection.get()));
	if (result == nullptr) {
		Fail("stream 100k rows", LastError(connection.get()));
		return;
	}

	// Read to the end. A null row means either the end or an error, so the error number decides.
	long rowCount = 0;
	while (mysql_fetch_row(result.get()) != nullptr)
		rowCount++;
	if (mysql_errno(connection.get()) != 0) {
		Fail("stream 100k rows", LastError(connection.get()));
		return;
	}

	const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now() - started);
	const std::string detail = std::to_string(rowCount) + " rows in " + std::to_string(elapsed.count()) + " ms";
	if (rowCount == 100000)
		Pass("stream 100k rows", detail);
	else
		Fail("stream 100k rows", detail);
}


// Stops a running query from a second connection, as the app's Stop button will, and checks that the rows
// received before the stop are usable and the connection still works afterwards
void
CheckKillQuery(const Target& target)
{
	std::string errorText;
	Connection connection = Connect(target, Transport::Plain, errorText);
	Connection killer = connection != nullptr ? Connect(target, Transport::Plain, errorText) : nullptr;
	if (connection == nullptr || killer == nullptr) {
		Fail("stop with KILL QUERY", errorText);
		return;
	}

	// Ten million rows: far more than fits in the network buffers, so the query is still running when killed
	constexpr long kFullRowCount = 10000000;
	if (mysql_query(connection.get(), ManyRowsQuery(7).c_str()) != 0) {
		Fail("stop with KILL QUERY", LastError(connection.get()));
		return;
	}

	long rowCount = 0;
	unsigned int streamError = 0;
	{
		Result result(mysql_use_result(connection.get()));
		if (result == nullptr) {
			Fail("stop with KILL QUERY", LastError(connection.get()));
			return;
		}

		// Read some rows, send the kill, then keep reading until the server ends the result
		const std::string killSql = "KILL QUERY " + std::to_string(mysql_thread_id(connection.get()));
		while (mysql_fetch_row(result.get()) != nullptr) {
			rowCount++;
			if (rowCount == 1000 && mysql_query(killer.get(), killSql.c_str()) != 0) {
				Fail("stop with KILL QUERY", "the kill itself failed, " + LastError(killer.get()));
				return;
			}
		}
		streamError = mysql_errno(connection.get());
	}

	if (streamError != kErrorQueryInterrupted || rowCount >= kFullRowCount) {
		Fail("stop with KILL QUERY", "expected error 1317, got " + std::to_string(streamError) + " after "
			+ std::to_string(rowCount) + " rows");
		return;
	}

	// KILL QUERY must stop the statement only, not the session
	std::string one;
	if (!QueryFirstValue(connection.get(), "SELECT 1", 0, one)) {
		Fail("stop with KILL QUERY", "the connection was unusable afterwards, " + LastError(connection.get()));
		return;
	}
	Pass("stop with KILL QUERY", "stopped after " + std::to_string(rowCount) + " rows, connection still works");
}


// Calls a stored procedure that returns two result sets
void
CheckCallWithTwoResultSets(const Target& target)
{
	if (target.schema.empty()) {
		Skip("CALL, 2 result sets", "set PROBE_SCHEMA to a test schema to run this");
		return;
	}

	std::string errorText;
	Connection connection = Connect(target, Transport::Plain, errorText);
	if (connection == nullptr) {
		Fail("CALL, 2 result sets", errorText);
		return;
	}

	// There is no DROP first: if the name is already taken, this fails and leaves the existing procedure alone
	if (mysql_query(connection.get(), "CREATE PROCEDURE spyhop_probe_two_sets() "
			"BEGIN SELECT 1 AS a; SELECT 2 AS b, 3 AS c; END") != 0) {
		Fail("CALL, 2 result sets", "could not create the procedure, " + LastError(connection.get()));
		return;
	}

	// Walk through everything the CALL returns. The final step has no columns: it is the CALL's own status.
	int resultSetCount = 0;
	std::string callError;
	if (mysql_query(connection.get(), "CALL spyhop_probe_two_sets()") != 0) {
		callError = LastError(connection.get());
	} else {
		int nextStatus = 0;
		do {
			Result result(mysql_use_result(connection.get()));
			if (result != nullptr) {
				resultSetCount++;
				while (mysql_fetch_row(result.get()) != nullptr) {
				}
			}
			result.reset();
			nextStatus = mysql_next_result(connection.get());
		} while (nextStatus == 0);

		// -1 means "no more results"; anything above 0 is an error
		if (nextStatus > 0)
			callError = LastError(connection.get());
	}

	// Remove the procedure this check created, whatever the outcome was
	if (mysql_query(connection.get(), "DROP PROCEDURE spyhop_probe_two_sets") != 0)
		std::printf("NOTE  could not drop spyhop_probe_two_sets, %s\n", LastError(connection.get()).c_str());

	if (!callError.empty())
		Fail("CALL, 2 result sets", callError);
	else if (resultSetCount != 2)
		Fail("CALL, 2 result sets", "expected 2 result sets, got " + std::to_string(resultSetCount));
	else
		Pass("CALL, 2 result sets", "both result sets received");
}

} // namespace


int
main()
{
	// Read where to connect
	Target target;
	target.host = EnvironmentValue("PROBE_HOST", "");
	target.port = static_cast<unsigned int>(std::strtoul(EnvironmentValue("PROBE_PORT", "3306").c_str(),
		nullptr, 10));
	target.user = EnvironmentValue("PROBE_USER", "");
	target.password = EnvironmentValue("PROBE_PASSWORD", "");
	target.schema = EnvironmentValue("PROBE_SCHEMA", "");
	if (target.host.empty() || target.user.empty()) {
		std::fprintf(stderr, "Set PROBE_HOST and PROBE_USER (and PROBE_PORT, PROBE_PASSWORD, PROBE_SCHEMA).\n");
		return 2;
	}

	// Start the driver once for the whole program, as the app will
	if (mysql_library_init(0, nullptr, nullptr) != 0) {
		std::fprintf(stderr, "mysql_library_init failed.\n");
		return 2;
	}
	std::printf("Client library %s, server %s:%u\n", mysql_get_client_info(), target.host.c_str(), target.port);

	// The plain check has to come first. MySQL 8+ remembers a successful login (caching_sha2_password), and
	// later logins then skip the RSA key exchange that an unencrypted first login needs. For the same reason
	// that exchange is only tested when this user has not logged in since the server started.
	CheckPlainConnection(target);
	CheckTlsConnection(target);
	CheckCompressedConnection(target);
	CheckStreaming(target);
	CheckKillQuery(target);
	CheckCallWithTwoResultSets(target);

	mysql_library_end();

	std::printf("\n%d passed, %d failed, %d skipped\n", gPassed, gFailed, gSkipped);
	return gFailed == 0 ? 0 : 1;
}
