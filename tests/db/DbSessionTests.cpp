// Tests of the database part against a real MySQL or MariaDB server.
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "core/db/DbError.h"
#include "core/db/DbSession.h"
#include "core/db/MetadataService.h"
#include "core/db/QueryExecutor.h"
#include "core/db/ServerVersion.h"
#include "core/tips/ExplainPlan.h"
#include "tests/db/TestServer.h"

using namespace spyhop;

namespace {

const TestServer&
Server()
{
	static const TestServer server = TestServer::FromEnvironment();
	return server;
}


ConnectionProfile
ProfileWith(SslMode mode)
{
	ConnectionProfile profile = Server().profile;
	profile.sslMode = mode;
	return profile;
}


// A SELECT returning 10^digits rows. It uses cross joins only, because the recursion limits of the two servers have
// different names.
std::string
ManyRows(int digits)
{
	const std::string tenRows = "(SELECT 0 AS n UNION ALL SELECT 1 UNION ALL SELECT 2 UNION ALL SELECT 3 UNION ALL SELECT 4 "
		"UNION ALL SELECT 5 UNION ALL SELECT 6 UNION ALL SELECT 7 UNION ALL SELECT 8 UNION ALL SELECT 9)";
	std::string sql = "SELECT d0.n, 'some text to give the row a realistic size' AS filler FROM " + tenRows + " AS d0";
	for (int digit = 1; digit < digits; digit++)
		sql += " CROSS JOIN " + tenRows + " AS d" + std::to_string(digit);
	return sql;
}


// A session, and a list of DROP statements for what a test creates. Nothing is dropped before it was created, so an
// object that was already there makes the test fail and stays as it is.
struct Session {
	DbSession db{ Server().profile, Server().password };
	std::vector<std::string> drops;

	~Session()
	{
		for (auto drop = drops.rbegin(); drop != drops.rend(); ++drop) {
			try {
				db.Query(*drop);
			} catch (const DbError& error) {
				MESSAGE("could not clean up: " << std::string(error.what()));
			}
		}
	}

	void
	Create(const std::string& kindAndName, const std::string& definition)
	{
		db.Query("CREATE " + kindAndName + " " + definition);
		drops.push_back("DROP " + kindAndName);
	}

	StatementResult
	Run(const std::string& sql, int rowLimit = 0, QueryRunMonitor* monitor = nullptr)
	{
		return QueryExecutor::Execute(db, sql, rowLimit, monitor);
	}

	// The connection must work normally after whatever happened before
	void
	CheckUsable()
	{
		const StatementResult result = Run("SELECT 7");
		CHECK(result.errorMessage.value_or("") == "");
		REQUIRE(result.resultSets.size() == 1);
		REQUIRE(result.resultSets[0]->RowCount() == 1);
		CHECK(result.resultSets[0]->Cell(0, 0) == CellValue("7"));
	}
};


// The error a connection attempt ends with. The number is 0 when it works.
DbError
ConnectError(const ConnectionProfile& profile, const std::string& password)
{
	try {
		DbSession session(profile, password);
		return DbError("", 0);
	} catch (const DbError& error) {
		MESSAGE("refused: " << std::string(error.what()));
		return error;
	}
}

} // namespace


// ---- Connecting ----

TEST_CASE("Connect: which server is this")
{
	Session session;
	const std::string version = MetadataService(session.db).GetServerVersion();
	MESSAGE("server " << version << std::string(IsMariaDbVersion(version) ? " (MariaDB)" : " (MySQL)"));
	CHECK_FALSE(version.empty());
	CHECK(session.db.CurrentSchema() == Server().profile.defaultSchema);
	CHECK(session.db.Ping());
}

TEST_CASE("Connect: encryption is used as the profile asks")
{
	CHECK(DbSession(ProfileWith(SslMode::None), Server().password).Cipher().empty());
	CHECK(DbSession(ProfileWith(SslMode::Preferred), Server().password).Cipher().empty() == !Server().hasTls);

	// Required never gives an unencrypted connection
	if (Server().hasTls)
		CHECK_FALSE(DbSession(ProfileWith(SslMode::Required), Server().password).Cipher().empty());
	else
		CHECK(ConnectError(ProfileWith(SslMode::Required), Server().password).Number() == 2026);

	// The certificate of the test server is self-signed, or there is none. The reason is checked too: with a clock that is
	// behind, a new certificate is refused as "not yet valid", and that would hide whether an untrusted one is.
	for (const SslMode mode : { SslMode::VerifyCA, SslMode::VerifyFull }) {
		if (Server().isTrustedByPassword) {
			// MariaDB 11.4 and later: the server proves with the password that the certificate is its own, so it is accepted
			// although nobody signed it
			CHECK_FALSE(DbSession(ProfileWith(mode), Server().password).Cipher().empty());
			continue;
		}
		const DbError error = ConnectError(ProfileWith(mode), Server().password);
		CHECK(error.Number() == 2026);
		if (Server().hasTls) {
			// The driver has two wordings, depending on how the certificate was made
			const std::string message = error.what();
			CHECK((message.find("self-signed") != std::string::npos || message.find("NOT trusted") != std::string::npos));
		}
	}
}

TEST_CASE("Connect: compression")
{
	ConnectionProfile profile = Server().profile;
	profile.useCompression = true;
	DbSession session(profile, Server().password);
	const QueryTable status = session.Query("SHOW SESSION STATUS LIKE 'Compression'");
	REQUIRE(status.RowCount() == 1);
	CHECK(status.Text(0, "Value") == "ON");
}

TEST_CASE("Connect: failures")
{
	// A wrong password, without the password in the message
	try {
		DbSession session(Server().profile, "wrong-password");
		FAIL("connected with a wrong password");
	} catch (const DbError& error) {
		CHECK(error.Number() == 1045);
		CHECK(std::string(error.what()).find("wrong-password") == std::string::npos);
	}

	// Nothing listens on this port
	ConnectionProfile profile = Server().profile;
	profile.port = 1;
	profile.connectTimeoutSeconds = 3;
	CHECK(ConnectError(profile, Server().password).Number() >= 2000);

	CHECK_THROWS_AS(DbSession(Server().profile, Server().password, "spyhop_no_such_schema"), DbError);
}

// ---- The app's own queries ----

TEST_CASE("Query: parameters are values and never SQL")
{
	Session session;
	const std::string awkward = "x' OR '1'='1 \\ \" ü € 😀";
	const std::string big(100000, 'b');
	const QueryTable table = session.db.Query("SELECT ? AS a, ? AS b, NULL AS c, 12 AS d, ? AS e", { awkward, big, "" });
	REQUIRE(table.RowCount() == 1);
	CHECK(table.Value(0, "a") == awkward);
	CHECK(table.Value(0, "b") == big);
	CHECK_FALSE(table.Value(0, "c").has_value());
	CHECK(table.Number(0, "d") == 12);
	CHECK(table.Value(0, "e") == "");

	CHECK_THROWS_AS(session.db.Query("SELECT * FROM spyhop_no_such_table WHERE a = ?", { "x" }), DbError);
	session.CheckUsable();
}

// ---- The user's statements ----

TEST_CASE("Execute: types and values of all columns")
{
	Session session;
	session.Create("TABLE spyhop_types", "(c_tiny TINYINT, c_small SMALLINT UNSIGNED, c_medium MEDIUMINT, c_int INT, "
		"c_big BIGINT UNSIGNED, c_dec DECIMAL(30,10), c_float FLOAT, c_double DOUBLE, c_bit BIT(12), c_year YEAR, "
		"c_date DATE, c_datetime DATETIME(3), c_ts TIMESTAMP NULL, c_time TIME, c_char CHAR(5), c_varchar VARCHAR(50), "
		"c_binary BINARY(3), c_varbinary VARBINARY(20), c_tinytext TINYTEXT, c_text TEXT, c_mediumtext MEDIUMTEXT, "
		"c_longtext LONGTEXT, c_tinyblob TINYBLOB, c_blob BLOB, c_mediumblob MEDIUMBLOB, c_longblob LONGBLOB, "
		"c_enum ENUM('a','b'), c_set SET('x','y'), c_json JSON, c_point POINT) DEFAULT CHARSET=utf8mb4");
	REQUIRE(session.Run("INSERT INTO spyhop_types VALUES (-5, 65535, -8388608, 7, 18446744073709551615, "
		"12345678901234567890.0123456789, 1.5, 2.25, b'100000001', 2024, '2024-02-29', '2024-02-29 12:34:56.789', "
		"'2024-02-29 01:02:03', '-838:59:59', 'ab', 'größe 😀', x'000102', x'FF00', 't', 'x', 'm', 'l', x'01', x'00', x'02', "
		"x'03', 'b', 'x,y', '{\"a\": 1}', ST_GeomFromText('POINT(1 2)'))").Succeeded());

	const StatementResult result = session.Run("SELECT * FROM spyhop_types");
	REQUIRE(result.Succeeded());
	const ResultSet& set = *result.resultSets.at(0);
	REQUIRE(set.RowCount() == 1);

	struct Expected {
		const char* typeName;
		ValueKind kind;
		CellValue value;
	};
	using namespace std::string_view_literals;
	const Expected expected[] = {
		{ "TINYINT", ValueKind::Number, "-5" },
		{ "SMALLINT UNSIGNED", ValueKind::Number, "65535" },
		{ "MEDIUMINT", ValueKind::Number, "-8388608" },
		{ "INT", ValueKind::Number, "7" },
		{ "BIGINT UNSIGNED", ValueKind::Number, "18446744073709551615" },
		{ "DECIMAL", ValueKind::Number, "12345678901234567890.0123456789" },
		{ "FLOAT", ValueKind::Number, "1.5" },
		{ "DOUBLE", ValueKind::Number, "2.25" },
		{ "BIT", ValueKind::Bit, "\x01\x01"sv },
		{ "YEAR", ValueKind::Number, "2024" },
		{ "DATE", ValueKind::DateTime, "2024-02-29" },
		{ "DATETIME", ValueKind::DateTime, "2024-02-29 12:34:56.789" },
		{ "TIMESTAMP", ValueKind::DateTime, "2024-02-29 01:02:03" },
		{ "TIME", ValueKind::Time, "-838:59:59" },
		{ "CHAR", ValueKind::Text, "ab" },
		{ "VARCHAR", ValueKind::Text, "größe 😀" },
		{ "BINARY", ValueKind::Binary, "\x00\x01\x02"sv },
		{ "VARBINARY", ValueKind::Binary, "\xff\x00"sv },
		{ "TINYTEXT", ValueKind::Text, "t" },
		{ "TEXT", ValueKind::Text, "x" },
		{ "MEDIUMTEXT", ValueKind::Text, "m" },
		{ "LONGTEXT", ValueKind::Text, "l" },
		{ "TINYBLOB", ValueKind::Binary, "\x01"sv },
		{ "BLOB", ValueKind::Binary, "\x00"sv },
		{ "MEDIUMBLOB", ValueKind::Binary, "\x02"sv },
		{ "LONGBLOB", ValueKind::Binary, "\x03"sv },
		{ "ENUM", ValueKind::Text, "b" },
		{ "SET", ValueKind::Text, "x,y" },
		{ "JSON", ValueKind::Text, "{\"a\": 1}" },
	};
	const int geometryColumn = static_cast<int>(std::size(expected));
	REQUIRE(set.ColumnCount() == geometryColumn + 1);
	for (int column = 0; column < geometryColumn; column++) {
		CAPTURE(set.Columns()[column].name);
		CHECK(set.Columns()[column].typeName == expected[column].typeName);
		CHECK(set.Columns()[column].kind == expected[column].kind);
		CHECK(set.Cell(0, column) == expected[column].value);
	}

	// MariaDB names the exact kind of geometry
	CHECK(set.Columns()[geometryColumn].kind == ValueKind::Binary);
	const std::string geometryName = set.Columns()[geometryColumn].typeName;
	CHECK((geometryName == "GEOMETRY" || geometryName == "POINT"));
	CHECK(set.Cell(0, geometryColumn)->size() == 25);
}

TEST_CASE("Execute: changed rows, new ids and errors")
{
	Session session;
	session.Create("TABLE spyhop_changes", "(id INT AUTO_INCREMENT PRIMARY KEY, a INT)");
	StatementResult result = session.Run("INSERT INTO spyhop_changes (a) VALUES (1), (2), (3)");
	CHECK(result.Succeeded());
	CHECK(result.rowsAffected == 3);
	CHECK(result.lastInsertId == 1);
	CHECK(result.resultSets.empty());

	// An UPDATE counts the rows it matched, also those that already had the value
	CHECK(session.Run("UPDATE spyhop_changes SET a = 1").rowsAffected == 3);
	CHECK(session.Run("SELECT * FROM spyhop_changes").rowsAffected == -1);

	result = session.Run("SELEC 1");
	CHECK(result.errorNumber == 1064);
	CHECK_FALSE(result.wasCancelled);
	session.CheckUsable();

	// Only one statement at a time
	CHECK(session.Run("SELECT 1; SELECT 2").errorNumber == 1064);
	session.CheckUsable();
}

TEST_CASE("Execute: an error in the middle of the rows keeps those that arrived")
{
	Session session;
	session.Create("TABLE spyhop_numbers", "(id INT PRIMARY KEY)");
	REQUIRE(session.Run("INSERT INTO spyhop_numbers SELECT a.n + 10 * b.n + 100 * c.n FROM (" + ManyRows(1) + ") AS a CROSS JOIN ("
		+ ManyRows(1) + ") AS b CROSS JOIN (" + ManyRows(1) + ") AS c").rowsAffected == 1000);

	// EXP(710) is more than a DOUBLE can hold
	const StatementResult result = session.Run("SELECT id, EXP(id) FROM spyhop_numbers ORDER BY id");
	CHECK(result.errorNumber == 1690);
	REQUIRE(result.resultSets.size() == 1);
	CHECK(result.resultSets[0]->RowCount() == 710);
	CHECK(result.resultSets[0]->IsInterrupted());
	session.CheckUsable();
}

TEST_CASE("Execute: 100,000 rows")
{
	Session session;
	QueryRunMonitor monitor;
	const StatementResult result = session.Run(ManyRows(5), 0, &monitor);
	REQUIRE(result.Succeeded());
	CHECK(result.resultSets[0]->RowCount() == 100000);
	CHECK(monitor.Snapshot().rowsReceived == 100000);
	MESSAGE("100,000 rows in " << result.duration.count() << " s");
}

TEST_CASE("Execute: the row limit stops the statement and never the next one")
{
	// After the kill the servers still send about 100,000 rows, which takes half a second or more, so this has few rounds
	Session session;
	for (int i = 0; i < 5; i++) {
		const StatementResult result = session.Run(ManyRows(7), 100);
		CHECK(result.Succeeded());
		REQUIRE(result.resultSets.size() == 1);
		CHECK(result.resultSets[0]->RowCount() == 100);
		CHECK(result.resultSets[0]->IsTruncated());
		session.CheckUsable();
	}

	// The limit is reached just before the end, so the kill arrives when the statement is already over
	for (int i = 0; i < 15; i++) {
		CHECK(session.Run(ManyRows(1), 9).resultSets.at(0)->IsTruncated());
		session.CheckUsable();
	}
}

TEST_CASE("Execute: a CALL with two results")
{
	Session session;
	session.Create("PROCEDURE spyhop_two_sets", "() BEGIN SELECT 1 AS a; SELECT 2 AS b, 3 AS c; END");
	const StatementResult result = session.Run("CALL spyhop_two_sets()");
	CHECK(result.Succeeded());
	REQUIRE(result.resultSets.size() == 2);
	CHECK(result.resultSets[0]->ColumnCount() == 1);
	CHECK(result.resultSets[1]->ColumnCount() == 2);
	CHECK(result.resultSets[1]->Cell(0, 1) == CellValue("3"));
	session.CheckUsable();
}

// ---- Stop ----

TEST_CASE("Stop: while rows arrive")
{
	Session session;
	QueryRunMonitor monitor;
	QueryRunSnapshot pressed;
	QueryRunSnapshot killed;
	std::thread stopper([&] {
		// Press Stop as soon as there are some rows
		while (monitor.Snapshot().rowsReceived < 1000)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		pressed = monitor.Snapshot();
		CHECK(session.db.RequestStop().value_or("") == "");
		killed = monitor.Snapshot();
	});
	const StatementResult result = session.Run(ManyRows(7), 0, &monitor);
	stopper.join();
	MESSAGE("Stop pressed after " << pressed.elapsed.count() << " s and " << pressed.rowsReceived << " rows, killed after "
		<< killed.elapsed.count() << " s and " << killed.rowsReceived << " rows, ended after " << result.duration.count()
		<< " s and " << result.resultSets.at(0)->RowCount() << " rows");

	CHECK(result.wasCancelled);
	REQUIRE(result.resultSets.size() == 1);
	CHECK(result.resultSets[0]->RowCount() >= 1000);
	CHECK(result.resultSets[0]->RowCount() < 10000000);
	CHECK(result.resultSets[0]->IsInterrupted());

	// Until the next script starts, nothing else runs
	CHECK(session.Run("SELECT 1").wasCancelled);
	session.db.ResetStop();
	session.CheckUsable();
}

TEST_CASE("Stop: while the server is still working")
{
	Session session;
	for (const char* sql : { "SELECT SLEEP(30)", "SELECT COUNT(*) FROM information_schema.TABLES WHERE SLEEP(30) = 0",
			"DO SLEEP(30)" }) {
		CAPTURE(sql);
		session.db.ResetStop();
		std::thread stopper([&] {
			std::this_thread::sleep_for(std::chrono::milliseconds(300));
			CHECK(session.db.RequestStop().value_or("") == "");
		});
		const StatementResult result = session.Run(sql);
		stopper.join();
		CHECK(result.duration < Seconds(10));
		session.db.ResetStop();
		session.CheckUsable();
	}
}

TEST_CASE("Stop: at any moment, without harm to the next statement")
{
	Session session;
	for (int i = 0; i < 40; i++) {
		session.db.ResetStop();
		std::thread stopper([&, i] {
			std::this_thread::sleep_for(std::chrono::microseconds(i * 150));
			CHECK(session.db.RequestStop().value_or("") == "");
		});
		session.Run(ManyRows(3));
		stopper.join();
		session.db.ResetStop();
		session.CheckUsable();
	}
}

// ---- Metadata ----

TEST_CASE("Metadata: columns and indexes for the tips, and the plan of a query")
{
	Session session;
	const std::string schema = *Server().profile.defaultSchema;
	session.Create("TABLE spyhop_tuning", "(id INT PRIMARY KEY, a INT, b VARCHAR(100), c TEXT, UNIQUE KEY z_unique (a, b(10)), "
		"KEY a_index (b), FULLTEXT KEY words (c)) ENGINE=InnoDB ROW_FORMAT=COMPACT");
	session.Create("VIEW spyhop_tuning_view", "AS SELECT id FROM spyhop_tuning");
	MetadataService metadata(session.db);
	const std::optional<TableTuningInfo> info = metadata.GetTuningInfo(schema, "spyhop_tuning");
	REQUIRE(info.has_value());
	CHECK(info->schema == schema);
	CHECK(info->table == "spyhop_tuning");
	CHECK_FALSE(info->isView);
	CHECK(info->rowEstimate.has_value());
	CHECK(info->rowFormat == "Compact");
	CHECK(info->columns.size() == 4);

	// The primary key first, then by name
	REQUIRE(info->indexes.size() == 4);
	CHECK(info->indexes[0].name == "PRIMARY");
	CHECK(info->indexes[0].isUnique);
	CHECK(info->indexes[1].name == "a_index");
	CHECK_FALSE(info->indexes[1].isUnique);
	CHECK(info->indexes[1].type == "BTREE");
	CHECK(info->indexes[2].type == "FULLTEXT");
	const IndexDetail& unique = info->indexes[3];
	CHECK(unique.isUnique);
	REQUIRE(unique.parts.size() == 2);
	CHECK(unique.parts[0].column == "a");
	CHECK_FALSE(unique.parts[0].prefixLength.has_value());
	CHECK(unique.parts[1].column == "b");
	CHECK(unique.parts[1].prefixLength == 10);

	const std::optional<TableTuningInfo> view = metadata.GetTuningInfo(schema, "spyhop_tuning_view");
	REQUIRE(view.has_value());
	CHECK(view->isView);
	CHECK(view->indexes.empty());
	CHECK_FALSE(metadata.GetTuningInfo(schema, "spyhop_missing").has_value());

	// Only MySQL 8 has indexes on expressions
	if (!IsMariaDbVersion(metadata.GetServerVersion())) {
		session.Create("TABLE spyhop_expression", "(id INT PRIMARY KEY, a INT, KEY on_expression ((a + 1)))");
		const std::optional<TableTuningInfo> expression = metadata.GetTuningInfo(schema, "spyhop_expression");
		REQUIRE(expression->indexes.size() == 2);
		CHECK(expression->indexes[1].parts[0].IsExpression());
	}

	// The plans of all statements that get tips
	for (const char* sql : { "SELECT * FROM spyhop_tuning WHERE a = 1 ORDER BY c", "UPDATE spyhop_tuning SET a = 1 WHERE c = 'x'",
			"DELETE FROM spyhop_tuning WHERE c = 'x'", "SELECT id FROM spyhop_tuning UNION SELECT 1" }) {
		CAPTURE(sql);
		const ExplainPlan plan = ExplainPlan::FromTable(session.db.Query(std::string("EXPLAIN ") + sql));
		REQUIRE(plan.rows.has_value());
		CHECK_FALSE(plan.rows->empty());
		CHECK_FALSE(plan.rows->front().selectType.empty());
	}
}

TEST_CASE("Metadata: everything the navigator shows")
{
	Session session;
	const std::string schema = *Server().profile.defaultSchema;
	session.Create("TABLE spyhop_orders", "(id INT NOT NULL, year INT NOT NULL, note VARCHAR(50) NULL, PRIMARY KEY (id, year)) "
		"ENGINE=InnoDB COMMENT='Größe'");
	session.Create("TABLE `spyhop items`", "(id INT PRIMARY KEY, order_id INT, order_year INT, CONSTRAINT spyhop_fk "
		"FOREIGN KEY (order_id, order_year) REFERENCES spyhop_orders (id, year)) ENGINE=InnoDB");
	session.Create("VIEW spyhop_view", "AS SELECT id FROM spyhop_orders");
	session.Create("PROCEDURE spyhop_procedure", "() SELECT 1");
	session.Create("FUNCTION spyhop_function", "() RETURNS INT DETERMINISTIC RETURN 1");
	session.Create("TRIGGER spyhop_trigger", "BEFORE INSERT ON spyhop_orders FOR EACH ROW SET NEW.note = 'x'");
	session.Create("EVENT spyhop_event", "ON SCHEDULE EVERY 1 YEAR STARTS CURRENT_TIMESTAMP + INTERVAL 1 YEAR DO SELECT 1");
	MetadataService metadata(session.db);

	// Schemas
	const std::vector<SchemaInfo> schemas = metadata.GetSchemas();
	const auto isNamed = [](const std::string& name) { return [name](const auto& item) { return item.name == name; }; };
	const auto testSchema = std::find_if(schemas.begin(), schemas.end(), isNamed(schema));
	REQUIRE(testSchema != schemas.end());
	CHECK_FALSE(testSchema->IsSystem());
	CHECK(testSchema->characterSet.has_value());
	CHECK(std::any_of(schemas.begin(), schemas.end(), [](const SchemaInfo& info) { return info.IsSystem(); }));

	// Tables and views
	const std::vector<TableInfo> tables = metadata.GetTables(schema);
	const auto orders = std::find_if(tables.begin(), tables.end(), isNamed("spyhop_orders"));
	const auto view = std::find_if(tables.begin(), tables.end(), isNamed("spyhop_view"));
	REQUIRE(orders != tables.end());
	REQUIRE(view != tables.end());
	CHECK_FALSE(orders->isView);
	CHECK(orders->engine == "InnoDB");
	CHECK(orders->comment == "Größe");
	CHECK(orders->rowEstimate.has_value());
	CHECK(view->isView);
	CHECK(metadata.GetTableRowEstimate(schema, "spyhop_orders").has_value());
	CHECK_FALSE(metadata.GetTableRowEstimate(schema, "spyhop_view").has_value());

	// Columns
	const std::vector<ColumnSummary> columns = metadata.GetColumns(schema, "spyhop_orders");
	REQUIRE(columns.size() == 3);
	CHECK(columns[0].name == "id");
	CHECK(columns[0].dataType.starts_with("int"));
	CHECK(columns[0].isPrimaryKey);
	CHECK_FALSE(columns[0].isNullable);
	CHECK(columns[2].dataType == "varchar(50)");
	CHECK_FALSE(columns[2].isPrimaryKey);
	CHECK(columns[2].isNullable);
	const std::vector<TableColumnName> allColumns = metadata.GetAllColumnNames(schema);
	CHECK(std::count_if(allColumns.begin(), allColumns.end(),
		[](const TableColumnName& column) { return column.tableName == "spyhop items"; }) == 3);

	// Primary keys, in the order of the key
	CHECK(metadata.GetPrimaryKeyColumns(schema, "spyhop_orders") == std::vector<std::string>{ "id", "year" });
	CHECK(metadata.GetPrimaryKeyColumns(schema, "spyhop_view").empty());

	// The CREATE statement of every kind of object
	using ObjectKind = MetadataService::ObjectKind;
	const std::vector<std::pair<ObjectKind, std::string>> objects = { { ObjectKind::Table, "spyhop items" },
		{ ObjectKind::View, "spyhop_view" }, { ObjectKind::Procedure, "spyhop_procedure" },
		{ ObjectKind::Function, "spyhop_function" }, { ObjectKind::Trigger, "spyhop_trigger" },
		{ ObjectKind::Event, "spyhop_event" } };
	for (const auto& [kind, name] : objects) {
		CAPTURE(name);
		const std::optional<std::string> sql = metadata.GetCreateStatement(kind, schema, name);
		REQUIRE(sql.has_value());
		CHECK(sql->starts_with("CREATE"));
		// MariaDB gives a trigger back as it was typed, without backticks
		CHECK(sql->find(name) != std::string::npos);
	}

	// Foreign keys
	const std::vector<ForeignKeyLink> links = metadata.GetForeignKeyLinks(schema);
	REQUIRE(links.size() == 1);
	CHECK(links[0].table == "spyhop items");
	CHECK(links[0].constraintName == "spyhop_fk");
	CHECK(links[0].columns == std::vector<std::string>{ "order_id", "order_year" });
	CHECK(links[0].referencedSchema == schema);
	CHECK(links[0].referencedTable == "spyhop_orders");
	CHECK(links[0].referencedColumns == std::vector<std::string>{ "id", "year" });

	// Routines, triggers and events
	const std::vector<RoutineInfo> routines = metadata.GetRoutines(schema);
	REQUIRE(routines.size() == 2);
	CHECK(routines[0].name == "spyhop_function");
	CHECK(routines[0].isFunction);
	CHECK_FALSE(routines[1].isFunction);

	// The window tests can have triggers in this schema at the same moment
	std::vector<TriggerInfo> triggers = metadata.GetTriggers(schema);
	std::erase_if(triggers, [](const TriggerInfo& trigger) { return trigger.tableName != "spyhop_orders"; });
	REQUIRE(triggers.size() == 1);
	CHECK(triggers[0].tableName == "spyhop_orders");
	CHECK(triggers[0].event == "INSERT");
	CHECK(triggers[0].timing == "BEFORE");
	const std::vector<EventInfo> events = metadata.GetEvents(schema);
	REQUIRE(events.size() == 1);
	CHECK(events[0].name == "spyhop_event");
}
