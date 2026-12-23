#include "core/db/DbSession.h"

#include <algorithm>
#include <array>

#include <mysql.h>

#include "core/db/DbError.h"
#include "core/db/FieldDescription.h"

namespace spyhop {

namespace {

// The driver's number for "SSL connection error"
constexpr unsigned int kSslConnectionError = 2026;

// The longest the user has to wait when the second connection for a stop cannot be opened
constexpr int kStopTimeoutSeconds = 5;

// Set once at startup
std::string gPluginDirectory;


struct StatementCloser {
	void operator()(MYSQL_STMT* statement) const { mysql_stmt_close(statement); }
};
using Statement = std::unique_ptr<MYSQL_STMT, StatementCloser>;


[[noreturn]] void
ThrowError(MYSQL* connection)
{
	throw DbError(mysql_error(connection), mysql_errno(connection));
}


[[noreturn]] void
ThrowError(MYSQL_STMT* statement)
{
	throw DbError(mysql_stmt_error(statement), mysql_stmt_errno(statement));
}


// Prepares the driver for use by several threads. Only the first call does something.
void
InitializeDriver()
{
	static std::once_flag once;
	std::call_once(once, [] {
		if (mysql_library_init(0, nullptr, nullptr) != 0)
			throw DbError("The database driver could not be started.", 0);
	});
}


std::vector<std::string>
FieldNames(MYSQL_RES* result)
{
	const MYSQL_FIELD* fields = mysql_fetch_fields(result);
	std::vector<std::string> names;
	for (unsigned int i = 0; i < mysql_num_fields(result); i++)
		names.emplace_back(fields[i].name, fields[i].name_length);
	return names;
}

} // namespace


void
DbSession::ConnectionCloser::operator()(st_mysql* connection) const
{
	mysql_close(connection);
}


void
DbSession::ResultFreer::operator()(st_mysql_res* result) const
{
	// This also reads and skips the rows that are still to come
	mysql_free_result(result);
}


void
DbSession::SetPluginDirectory(const std::string& directory)
{
	gPluginDirectory = directory;
}


DbSession::DbSession(const ConnectionProfile& profile, const std::string& password, const std::optional<std::string>& schema)
	:
	fProfile(profile),
	fPassword(password)
{
	InitializeDriver();
	fConnection = Open(schema ? schema : profile.defaultSchema);
}


DbSession::~DbSession() = default;


DbSession::Connection
DbSession::Open(const std::optional<std::string>& schema) const
{
	Connection connection(mysql_init(nullptr));
	if (connection == nullptr)
		throw std::bad_alloc();
	MYSQL* mysql = connection.get();

	const unsigned int timeout = fProfile.connectTimeoutSeconds;
	mysql_options(mysql, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);
	mysql_options(mysql, MYSQL_SET_CHARSET_NAME, "utf8mb4");
	if (fProfile.useCompression)
		mysql_options(mysql, MYSQL_OPT_COMPRESS, nullptr);
	if (!gPluginDirectory.empty())
		mysql_options(mysql, MYSQL_PLUGIN_DIR, gPluginDirectory.c_str());

	// Without this a hostile server could ask the driver for any file of the user (LOAD DATA LOCAL)
	const unsigned int allowLocalFiles = 0;
	mysql_options(mysql, MYSQL_OPT_LOCAL_INFILE, &allowLocalFiles);

	// The driver can check a certificate completely or not at all, so VerifyCA also checks the host name. That is stricter
	// than its name says, never weaker.
	const my_bool useTls = fProfile.sslMode != SslMode::None;
	const my_bool verifyCertificate = fProfile.sslMode == SslMode::VerifyCA || fProfile.sslMode == SslMode::VerifyFull;
	mysql_options(mysql, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &verifyCertificate);
	mysql_options(mysql, MYSQL_OPT_SSL_ENFORCE, &useTls);

	// CLIENT_MULTI_RESULTS is needed for a CALL that returns rows. CLIENT_FOUND_ROWS makes an UPDATE count the rows it
	// matched, also those that already had the new value, like the C# app does.
	if (mysql_real_connect(mysql, fProfile.host.c_str(), fProfile.userName.c_str(), fPassword.c_str(),
			schema && !schema->empty() ? schema->c_str() : nullptr, fProfile.port, nullptr,
			CLIENT_MULTI_RESULTS | CLIENT_FOUND_ROWS) == nullptr)
		ThrowError(mysql);

	// With certificate checking off, the driver connects WITHOUT encryption and without an error when the server has none.
	// That must never happen to a user who asked for it.
	const bool isTlsRequired = fProfile.sslMode != SslMode::None && fProfile.sslMode != SslMode::Preferred;
	if (isTlsRequired && mysql_get_ssl_cipher(mysql) == nullptr) {
		throw DbError("This connection requires SSL, but the server does not offer it. The connection was closed.",
			kSslConnectionError);
	}
	return connection;
}


std::string
DbSession::Cipher() const
{
	const char* cipher = mysql_get_ssl_cipher(fConnection.get());
	return cipher != nullptr ? cipher : std::string();
}


// ---- The app's own queries ----


QueryTable
DbSession::Query(const std::string& sql, const std::vector<std::string>& parameters)
{
	return parameters.empty() ? QueryText(sql) : QueryPrepared(sql, parameters);
}


int64_t
DbSession::Execute(const std::string& sql, const std::vector<SqlParameter>& parameters)
{
	// Without parameters the text protocol is used: it knows every statement, SAVEPOINT too
	if (parameters.empty()) {
		MYSQL* mysql = fConnection.get();
		if (mysql_real_query(mysql, sql.data(), sql.size()) != 0)
			ThrowError(mysql);
		int64_t rowCount = 0;
		while (true) {
			// A CALL can have several results
			const Result result(mysql_store_result(mysql));
			if (result == nullptr) {
				if (mysql_field_count(mysql) > 0)
					ThrowError(mysql);
				rowCount += static_cast<int64_t>(mysql_affected_rows(mysql));
			}
			const int status = mysql_next_result(mysql);
			if (status > 0)
				ThrowError(mysql);
			if (status < 0)
				return rowCount;
		}
	}

	const Statement statement(mysql_stmt_init(fConnection.get()));
	if (statement == nullptr)
		throw std::bad_alloc();
	MYSQL_STMT* stmt = statement.get();
	if (mysql_stmt_prepare(stmt, sql.data(), sql.size()) != 0)
		ThrowError(stmt);
	if (mysql_stmt_param_count(stmt) != parameters.size())
		throw std::invalid_argument("the number of parameters does not match the statement");

	std::vector<MYSQL_BIND> inputs(parameters.size());
	std::vector<uint64_t> numbers(parameters.size());
	for (size_t i = 0; i < parameters.size(); i++) {
		const std::optional<std::string>& value = parameters[i].value;
		MYSQL_BIND& input = inputs[i];
		if (!value) {
			input.buffer_type = MYSQL_TYPE_NULL;
			continue;
		}
		if (parameters[i].kind == SqlParameter::Kind::Integer) {
			// Two's complement: the same bytes for a negative number, which is marked as signed
			const bool isNegative = value->starts_with('-');
			numbers[i] = isNegative ? static_cast<uint64_t>(std::stoll(*value)) : std::stoull(*value);
			input.buffer_type = MYSQL_TYPE_LONGLONG;
			input.buffer = &numbers[i];
			input.is_unsigned = !isNegative;
			continue;
		}
		input.buffer_type = parameters[i].kind == SqlParameter::Kind::Decimal ? MYSQL_TYPE_NEWDECIMAL
			: parameters[i].kind == SqlParameter::Kind::Binary ? MYSQL_TYPE_BLOB : MYSQL_TYPE_STRING;
		input.buffer = const_cast<char*>(value->data());
		input.buffer_length = value->size();
	}
	if (mysql_stmt_bind_param(stmt, inputs.data()) != 0 || mysql_stmt_execute(stmt) != 0)
		ThrowError(stmt);
	return static_cast<int64_t>(mysql_stmt_affected_rows(stmt));
}


std::optional<std::string>
DbSession::CurrentSchema()
{
	return Query("SELECT DATABASE() AS CURRENT_SCHEMA").Value(0, "CURRENT_SCHEMA");
}


bool
DbSession::Ping()
{
	return mysql_ping(fConnection.get()) == 0;
}


QueryTable
DbSession::QueryText(const std::string& sql)
{
	MYSQL* mysql = fConnection.get();
	if (mysql_real_query(mysql, sql.data(), sql.size()) != 0)
		ThrowError(mysql);
	const Result result(mysql_store_result(mysql));
	if (result == nullptr) {
		// No result is only right for a statement without columns
		if (mysql_errno(mysql) != 0)
			ThrowError(mysql);
		return QueryTable();
	}

	QueryTable table(FieldNames(result.get()));
	while (MYSQL_ROW row = mysql_fetch_row(result.get())) {
		const unsigned long* lengths = mysql_fetch_lengths(result.get());
		QueryTable::Row values;
		for (unsigned int i = 0; i < mysql_num_fields(result.get()); i++)
			values.push_back(row[i] != nullptr ? std::optional(std::string(row[i], lengths[i])) : std::nullopt);
		table.AddRow(std::move(values));
	}
	return table;
}


QueryTable
DbSession::QueryPrepared(const std::string& sql, const std::vector<std::string>& parameters)
{
	const Statement statement(mysql_stmt_init(fConnection.get()));
	if (statement == nullptr)
		throw std::bad_alloc();
	MYSQL_STMT* stmt = statement.get();
	if (mysql_stmt_prepare(stmt, sql.data(), sql.size()) != 0)
		ThrowError(stmt);
	if (mysql_stmt_param_count(stmt) != parameters.size())
		throw std::invalid_argument("the number of parameters does not match the statement");

	// The parameters, all as text
	std::vector<MYSQL_BIND> inputs(parameters.size());
	for (size_t i = 0; i < parameters.size(); i++) {
		inputs[i].buffer_type = MYSQL_TYPE_STRING;
		inputs[i].buffer = const_cast<char*>(parameters[i].data());
		inputs[i].buffer_length = parameters[i].size();
	}
	if (mysql_stmt_bind_param(stmt, inputs.data()) != 0 || mysql_stmt_execute(stmt) != 0)
		ThrowError(stmt);

	const Result description(mysql_stmt_result_metadata(stmt));
	if (description == nullptr)
		return QueryTable();

	// The values, all converted to text. Most fit into these buffers; a longer one is read again below.
	struct Output {
		std::array<char, 256> buffer;
		unsigned long length = 0;
		my_bool isNull = 0;
	};
	std::vector<Output> outputs(mysql_num_fields(description.get()));
	std::vector<MYSQL_BIND> binds(outputs.size());
	for (size_t i = 0; i < outputs.size(); i++) {
		binds[i].buffer_type = MYSQL_TYPE_STRING;
		binds[i].buffer = outputs[i].buffer.data();
		binds[i].buffer_length = outputs[i].buffer.size();
		binds[i].length = &outputs[i].length;
		binds[i].is_null = &outputs[i].isNull;
	}
	if (mysql_stmt_bind_result(stmt, binds.data()) != 0 || mysql_stmt_store_result(stmt) != 0)
		ThrowError(stmt);

	QueryTable table(FieldNames(description.get()));
	while (true) {
		// A value that does not fit its buffer is reported as "truncated", which is no error here
		const int status = mysql_stmt_fetch(stmt);
		if (status == MYSQL_NO_DATA)
			return table;
		if (status != 0 && status != MYSQL_DATA_TRUNCATED)
			ThrowError(stmt);

		QueryTable::Row values;
		for (size_t i = 0; i < outputs.size(); i++) {
			const Output& output = outputs[i];
			if (output.isNull) {
				values.push_back(std::nullopt);
				continue;
			}
			std::string value(output.buffer.data(), std::min<size_t>(output.length, output.buffer.size()));
			if (output.length > output.buffer.size()) {
				value.resize(output.length);
				unsigned long length = 0;
				MYSQL_BIND whole{};
				whole.buffer_type = MYSQL_TYPE_STRING;
				whole.buffer = value.data();
				whole.buffer_length = value.size();
				whole.length = &length;
				if (mysql_stmt_fetch_column(stmt, &whole, static_cast<unsigned int>(i), 0) != 0)
					ThrowError(stmt);
			}
			values.push_back(std::move(value));
		}
		table.AddRow(std::move(values));
	}
}


// ---- The user's statements ----


void
DbSession::Start(const std::string& sql)
{
	fColumns.clear();
	fRowsAffected = -1;
	fLastInsertId = 0;
	{
		const std::lock_guard lock(fStopMutex);
		if (fIsStopRequested)
			throw DbError("The statement was stopped before it started.", DbError::kQueryInterrupted);
		fIsRunning = true;
		fWasKilled = false;
	}

	if (mysql_real_query(fConnection.get(), sql.data(), sql.size()) != 0)
		ThrowError(fConnection.get());
	UseResult();
}


// Makes the result that just arrived the current one. Its rows stay on the server until they are read.
void
DbSession::UseResult()
{
	MYSQL* mysql = fConnection.get();
	fColumns.clear();
	fResult.reset(mysql_use_result(mysql));
	if (fResult != nullptr) {
		const MYSQL_FIELD* fields = mysql_fetch_fields(fResult.get());
		for (unsigned int i = 0; i < mysql_num_fields(fResult.get()); i++)
			fColumns.push_back(DescribeField(fields[i]));
		return;
	}
	if (mysql_field_count(mysql) > 0)
		ThrowError(mysql);

	// A result without columns: only counts. The counts of several results are added up.
	fRowsAffected = std::max<int64_t>(0, fRowsAffected) + static_cast<int64_t>(mysql_affected_rows(mysql));
	if (const uint64_t insertId = mysql_insert_id(mysql); insertId != 0)
		fLastInsertId = insertId;
}


bool
DbSession::ReadRow(std::vector<CellValue>& values)
{
	if (fResult == nullptr)
		return false;
	const MYSQL_ROW row = mysql_fetch_row(fResult.get());
	if (row == nullptr) {
		// This is the end or an error
		if (mysql_errno(fConnection.get()) != 0)
			ThrowError(fConnection.get());
		return false;
	}

	const unsigned long* lengths = mysql_fetch_lengths(fResult.get());
	values.resize(fColumns.size());
	for (size_t i = 0; i < values.size(); i++)
		values[i] = row[i] != nullptr ? CellValue(std::string_view(row[i], lengths[i])) : std::nullopt;
	return true;
}


bool
DbSession::NextResult()
{
	fResult.reset();
	fColumns.clear();
	const int status = mysql_next_result(fConnection.get());
	if (status > 0)
		ThrowError(fConnection.get());
	if (status < 0)
		return false;
	UseResult();
	return true;
}


void
DbSession::Finish(bool abandon) noexcept
{
	MYSQL* mysql = fConnection.get();
	if (abandon) {
		try {
			const std::lock_guard lock(fStopMutex);
			if (fIsRunning)
				KillStatement();
		} catch (const std::exception&) {
			// Then the rest of the rows has to be read and skipped, which only takes longer
		}
	}

	// Skip everything that was not read
	fResult.reset();
	fColumns.clear();
	while (mysql_more_results(mysql) && mysql_next_result(mysql) == 0)
		mysql_free_result(mysql_use_result(mysql));

	// From here on a stop has nothing to kill. This waits for one that is on its way.
	bool wasKilled = false;
	{
		const std::lock_guard lock(fStopMutex);
		fIsRunning = false;
		wasKilled = fWasKilled;
	}

	// A kill that arrived after the statement had ended stays pending in the session. This empty statement takes it, so it
	// cannot hit the user's next one. An error is expected here.
	if (wasKilled) {
		static constexpr std::string_view kNothing = "DO SLEEP(0)";
		mysql_real_query(mysql, kNothing.data(), kNothing.size());
	}
}


// ---- Stop ----


std::optional<std::string>
DbSession::RequestStop()
{
	fIsStopRequested = true;
	try {
		const std::lock_guard lock(fStopMutex);
		if (fIsRunning)
			KillStatement();
		return std::nullopt;
	} catch (const std::exception& error) {
		return error.what();
	}
}


// Call this with fStopMutex held
void
DbSession::KillStatement()
{
	ConnectionProfile profile = fProfile;
	profile.connectTimeoutSeconds = std::min(profile.connectTimeoutSeconds, kStopTimeoutSeconds);
	profile.useCompression = false;
	profile.defaultSchema.reset();

	// The number identifies this session on the server
	DbSession killer(profile, fPassword);
	fWasKilled = true;
	killer.Query("KILL QUERY " + std::to_string(mysql_thread_id(fConnection.get())));
}

} // namespace spyhop
