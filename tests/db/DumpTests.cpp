// Export and import against a real server: what was exported is dropped, imported, and exported again
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

#include "core/db/DbSession.h"
#include "core/db/ServerVersion.h"
#include "core/dump/DumpExporter.h"
#include "core/dump/ScriptImporter.h"
#include "tests/core/TempFolder.h"
#include "tests/db/TestServer.h"

using namespace spyhop;

namespace {

// Two schemas of their own, made and dropped with the administrator's account
class DumpSchemas {
public:
	DumpSchemas()
		:
		session(server.profile, server.password),
		isMariaDb(IsMariaDbVersion(session.Query("SELECT VERSION() AS V").Text(0, "V")))
	{
		Drop();
	}

	~DumpSchemas() { Drop(); }

	void
	Drop()
	{
		session.Query("DROP DATABASE IF EXISTS spyhop_test_dump_a");
		session.Query("DROP DATABASE IF EXISTS `spyhop_test_dump b`");
	}

	std::vector<DumpObject>
	Objects()
	{
		std::vector<DumpObject> objects;
		for (const DumpObject& object : DumpExporter::ReadObjects(session)) {
			if (object.schema.starts_with("spyhop_test_dump"))
				objects.push_back(object);
		}
		return objects;
	}

	const TestServer server = TestServer::AdminFromEnvironment();
	DbSession session;
	const bool isMariaDb;
};


std::string
ReadAll(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	std::ostringstream text;
	text << file.rdbuf();
	return text.str();
}

} // namespace


TEST_CASE("Dump: everything comes back as it was")
{
	DumpSchemas schemas;
	DbSession& session = schemas.session;

	// Tables with values of every kind, a generated column, a zero in an AUTO_INCREMENT column, and keys in both directions
	session.Query("CREATE DATABASE spyhop_test_dump_a DEFAULT CHARACTER SET utf8mb4");
	session.Query("CREATE DATABASE `spyhop_test_dump b` DEFAULT CHARACTER SET latin1");
	session.Query("USE spyhop_test_dump_a");
	session.Query("SET sql_mode = 'NO_AUTO_VALUE_ON_ZERO'");
	session.Query("SET time_zone = '+05:00'");
	session.Query("SET foreign_key_checks = 0");
	session.Query("CREATE TABLE a_child (id INT PRIMARY KEY, parent_id INT, "
		"CONSTRAINT child_fk FOREIGN KEY (parent_id) REFERENCES parent (id))");
	session.Query("CREATE TABLE parent (id INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(100), twice INT AS (CHAR_LENGTH(name) * 2) STORED, "
		"price DECIMAL(20,6), ratio DOUBLE, flags BIT(10), content BLOB, note TEXT, at_time TIMESTAMP(3) NULL, "
		"day DATE, span TIME, place GEOMETRY, extra JSON, kind ENUM('a','b''c'), u BIGINT UNSIGNED)");
	session.Query("INSERT INTO parent (id, name, price, ratio, flags, content, note, at_time, day, span, place, extra, kind, u) "
		"VALUES (0, 'zero', -12.500000, 1e-300, b'1000000001', 0x00FF27, 'it''s; a \\\\ \"x\" \\n\\r\\0\\Z é 漢 😀', "
		"'2026-03-04 05:06:07.891', '0000-00-00', '-838:59:59', ST_GeomFromText('POINT(1 2)', 0), "
		"'{\"k\": \"a\\\\\\\\b\"}', 'b''c', 18446744073709551615), "
		"(7, '', NULL, NULL, NULL, '', '-- no comment', NULL, NULL, NULL, NULL, NULL, NULL, NULL)");
	session.Query("INSERT INTO a_child VALUES (1, 0), (2, 7)");
	session.Query("SET foreign_key_checks = 1");
	session.Query("CREATE TABLE `spyhop_test_dump b`.`odd ``name; x` (`a ``b` VARCHAR(20) DEFAULT 'x;y') COMMENT='it''s'");
	session.Query("INSERT INTO `spyhop_test_dump b`.`odd ``name; x` VALUES ('é')");

	// Views that use each other against the alphabet, also in the other schema, and a function
	session.Query("CREATE FUNCTION plus_one(n INT) RETURNS INT DETERMINISTIC NO SQL RETURN n + 1");
	session.Query("CREATE VIEW z_view AS SELECT id, plus_one(id) AS next_id FROM parent");
	session.Query("CREATE VIEW `spyhop_test_dump b`.b_view AS SELECT next_id FROM z_view");
	session.Query("CREATE VIEW a_view AS SELECT next_id FROM `spyhop_test_dump b`.b_view");

	// Code with its own mode, and two triggers whose order is not the alphabet's
	session.Query("SET sql_mode = 'ANSI_QUOTES,STRICT_ALL_TABLES'");
	session.Query("CREATE PROCEDURE quotes(OUT answer INT) BEGIN\n  SELECT COUNT(*) INTO answer FROM \"parent\";\nEND");
	session.Query("SET sql_mode = 'STRICT_ALL_TABLES'");
	session.Query("CREATE TRIGGER t_second BEFORE INSERT ON a_child FOR EACH ROW SET NEW.parent_id = 7");
	session.Query("CREATE TRIGGER t_first BEFORE INSERT ON a_child FOR EACH ROW FOLLOWS t_second SET NEW.parent_id = 0");
	session.Query("CREATE EVENT later ON SCHEDULE AT '2037-01-01 00:00:00' DISABLE DO SELECT 1");
	if (schemas.isMariaDb) {
		session.Query("CREATE SEQUENCE numbers START WITH 100 INCREMENT BY 10");
		session.Query("SELECT NEXTVAL(numbers)");
	}

	// Export, drop, import
	const TempFolder folder;
	const std::filesystem::path path = folder.Path() / "dump.sql";
	DumpOptions options;
	options.objects = schemas.Objects();
	CHECK(options.objects.size() == (schemas.isMariaDb ? 7 : 6));
	options.withRoutines = true;
	options.rowsPerInsert = 1;
	const auto exportTo = [&](const std::filesystem::path& target) {
		DbSession own(schemas.server.profile, schemas.server.password);
		return DumpExporter(own, own).WriteFile(target, options, "now");
	};
	CHECK(exportTo(path) == 5);
	const std::string script = ReadAll(path);
	const QueryTable before = session.Query("SELECT *, ST_AsText(place) AS place_text FROM parent ORDER BY id");
	schemas.Drop();
	{
		// Another time zone and mode in the session that imports
		DbSession own(schemas.server.profile, schemas.server.password);
		own.Query("SET time_zone = '-03:00'");
		own.Query("SET sql_mode = 'STRICT_ALL_TABLES,NO_ZERO_DATE,NO_ZERO_IN_DATE'");
		const ImportResult result = ScriptImporter::RunFile(path, own, own, true);
		for (const std::string& error : result.errors)
			MESSAGE(error);
		CHECK(result.end == ImportResult::End::Finished);
		CHECK(result.uncommittedCount == 0);
		CHECK(own.Query("SELECT @@time_zone AS Z").Text(0, "Z") == "-03:00");
	}

	// The same rows, and the same script
	session.Query("USE spyhop_test_dump_a");
	const QueryTable after = session.Query("SELECT *, ST_AsText(place) AS place_text FROM parent ORDER BY id");
	REQUIRE(after.RowCount() == before.RowCount());
	for (int row = 0; row < before.RowCount(); row++) {
		for (const std::string& column : before.ColumnNames()) {
			CAPTURE(column);
			CHECK(after.Value(row, column) == before.Value(row, column));
		}
	}
	const std::filesystem::path secondPath = folder.Path() / "second.sql";
	exportTo(secondPath);
	const std::string second = ReadAll(secondPath);
	CHECK(second.size() == script.size());
	CHECK(second == script);

	// The code works as before: "parent" is a name in it. The second trigger wins.
	session.Query("SET sql_mode = 'STRICT_ALL_TABLES'");
	session.Query("CALL quotes(@answer)");
	CHECK(session.Query("SELECT @answer AS A").Text(0, "A") == "2");
	session.Query("INSERT INTO a_child VALUES (3, NULL)");
	CHECK(session.Query("SELECT parent_id FROM a_child WHERE id = 3").Text(0, "parent_id") == "0");
	CHECK(session.Query("SELECT next_id FROM a_view ORDER BY next_id").Text(1, "next_id") == "8");
	if (schemas.isMariaDb)
		CHECK(session.Query("SELECT NEXTVAL(numbers) AS N").Number(0, "N").value_or(0) > 100);
}


TEST_CASE("Dump: Stop, during an export and during an import")
{
	DumpSchemas schemas;
	schemas.session.Query("CREATE DATABASE spyhop_test_dump_a");
	schemas.session.Query("CREATE TABLE spyhop_test_dump_a.big (id INT PRIMARY KEY, note VARCHAR(200))");
	std::string insert = "INSERT INTO spyhop_test_dump_a.big VALUES (0, REPEAT('x', 200))";
	for (int i = 1; i < 2000; i++)
		insert += ", (" + std::to_string(i) + ", REPEAT('x', 200))";
	schemas.session.Query(insert);
	for (int i = 1; i <= 6; i++) {
		schemas.session.Query("INSERT INTO spyhop_test_dump_a.big SELECT id + " + std::to_string(2000 * (1 << (i - 1)))
			+ ", note FROM spyhop_test_dump_a.big");
	}

	// The export is stopped from another thread, as the window does it
	const TempFolder folder;
	const std::filesystem::path path = folder.Path() / "dump.sql";
	DumpOptions options;
	options.objects = schemas.Objects();
	{
		DbSession own(schemas.server.profile, schemas.server.password);
		DumpExporter exporter(own, own);
		std::thread stopper;
		exporter.onProgress = [&](const DumpProgress& progress) {
			if (progress.rowCount >= 2000 && !stopper.joinable())
				stopper = std::thread([&] { own.RequestStop(); });
		};
		CHECK_THROWS_AS(exporter.WriteFile(path, options, "now"), DumpExporter::Stopped);
		stopper.join();
	}
	CHECK_FALSE(std::filesystem::exists(path));
	CHECK_FALSE(std::filesystem::exists(folder.Path() / "dump.sql.part"));

	// All rows, in the usual size of statements
	{
		DbSession own(schemas.server.profile, schemas.server.password);
		CHECK(DumpExporter(own, own).WriteFile(path, options, "now") == 128000);
	}

	// A statement that waits is interrupted
	std::ofstream(folder.Path() / "slow.sql") << "SELECT 1;\nDO SLEEP(30);\nSELECT 2;";
	DbSession own(schemas.server.profile, schemas.server.password);
	std::thread stopper([&] {
		std::this_thread::sleep_for(std::chrono::milliseconds(500));
		own.RequestStop();
	});
	const auto start = std::chrono::steady_clock::now();
	const ImportResult result = ScriptImporter::RunFile(folder.Path() / "slow.sql", own, own, false);
	stopper.join();
	CHECK(result.end == ImportResult::End::StoppedByUser);

	// An interrupted SLEEP is no error for the server
	CHECK(result.statementCount <= 2);
	CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(15));
}


TEST_CASE("Dump: a script says what it did not commit, and statements for other servers are left out")
{
	DumpSchemas schemas;
	schemas.session.Query("CREATE DATABASE spyhop_test_dump_a");
	const TempFolder folder;
	const std::filesystem::path path = folder.Path() / "script.sql";
	std::ofstream(path) << "/*M!999999\\- enable the sandbox mode */ \n-- a comment\n"
		"/*!40101 SET @OLD_CHARACTER_SET_CLIENT=@@CHARACTER_SET_CLIENT */;\n/*!999999 SELECT nothing */;\n"
		"/*M!100616 SET @OLD_NOTE_VERBOSITY=@@NOTE_VERBOSITY */;\n"
		"USE spyhop_test_dump_a;\nCREATE TABLE t (id INT PRIMARY KEY) ENGINE=InnoDB;\nSET autocommit=0;\n"
		"INSERT INTO t VALUES (1);\nCOMMIT;\nINSERT INTO t VALUES (2);\nINSERT INTO t VALUES (3);\n";
	{
		DbSession own(schemas.server.profile, schemas.server.password);
		const ImportResult result = ScriptImporter::RunFile(path, own, own, true);
		for (const std::string& error : result.errors)
			MESSAGE(error);
		CHECK(result.end == ImportResult::End::Finished);
		CHECK(result.uncommittedCount == 2);
	}
	CHECK(schemas.session.Query("SELECT COUNT(*) AS N FROM spyhop_test_dump_a.t").Text(0, "N") == "1");
}


// Files of the servers' own programs: set SPYHOP_TEST_SCRIPT to one that was made for this server. With SPYHOP_TEST_DUMP the
// schema spyhop_test_tool is exported to that file afterwards.
TEST_CASE("Dump: a file from mysqldump" * doctest::skip(std::getenv("SPYHOP_TEST_SCRIPT") == nullptr))
{
	const TestServer server = TestServer::AdminFromEnvironment();
	DbSession own(server.profile, server.password);
	const ImportResult result = ScriptImporter::RunFile(std::getenv("SPYHOP_TEST_SCRIPT"), own, own, true);
	for (const std::string& error : result.errors)
		MESSAGE(error);
	CHECK(result.end == ImportResult::End::Finished);
	CHECK(result.statementCount > 5);
	CHECK(result.uncommittedCount == 0);

	const char* target = std::getenv("SPYHOP_TEST_DUMP");
	if (target == nullptr)
		return;
	DumpOptions options;
	for (const DumpObject& object : DumpExporter::ReadObjects(own)) {
		if (object.schema == "spyhop_test_tool")
			options.objects.push_back(object);
	}
	options.withRoutines = true;
	DumpExporter(own, own).WriteFile(target, options, "now");
}
