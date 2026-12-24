// Tests of the script importer, ported from ScriptRunnerTests.cs in the C# app, and of the parts of the exporter that need no
// server
#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "core/db/DbError.h"
#include "core/dump/DumpExporter.h"
#include "core/dump/ScriptImporter.h"
#include "tests/core/TempFolder.h"

using namespace spyhop;
using End = ImportResult::End;

namespace {

struct Run {
	ImportResult result;
	std::vector<std::string> executed;
};


// Runs a script with a "server" that only remembers the statements, and fails for "BAD" and "LOST"
Run
RunScript(const std::string& script, bool stopOnError = true)
{
	Run run;
	std::istringstream stream(script);
	run.result = ScriptImporter::Run(stream, [&](const std::string& sql) {
		if (sql == "BAD")
			throw DbError("boom", 1064);
		if (sql == "LOST")
			throw DbError("gone", 2013);
		run.executed.push_back(sql);
	}, stopOnError, [] { return false; });
	return run;
}


// A server for the exporter: answers by the text of the query. It has no rows in its tables.
class FakeServer : public QuerySource, public StatementConnection {
public:
	std::map<std::string, QueryTable> answers;
	std::vector<std::string> queries;
	bool isStopRequested = false;

	QueryTable
	Query(const std::string& sql, const std::vector<std::string>& parameters) override
	{
		queries.push_back(sql);
		for (const auto& [part, answer] : answers) {
			if (sql.find(part) != std::string::npos)
				return answer;
		}
		(void)parameters;
		return QueryTable();
	}

	void Start(const std::string& sql) override { queries.push_back(sql); }
	const std::vector<ResultColumn>& Columns() const override { return fColumns; }
	bool ReadRow(std::vector<CellValue>&) override { return false; }
	bool NextResult() override { return false; }
	int64_t RowsAffected() const override { return -1; }
	uint64_t LastInsertId() const override { return 0; }
	void Finish(bool) noexcept override {}
	bool IsStopRequested() const override { return isStopRequested; }

private:
	std::vector<ResultColumn> fColumns;
};


QueryTable
OneRow(std::vector<std::string> names, QueryTable::Row row)
{
	QueryTable table(std::move(names));
	table.AddRow(std::move(row));
	return table;
}

} // namespace


TEST_CASE("Import: every statement runs in order")
{
	const Run run = RunScript("SET NAMES utf8mb4;\nCREATE TABLE t (id int);\nINSERT INTO t VALUES (1);\n");
	CHECK(run.executed
		== std::vector<std::string>{ "SET NAMES utf8mb4", "CREATE TABLE t (id int)", "INSERT INTO t VALUES (1)" });
	CHECK(run.result.statementCount == 3);
	CHECK(run.result.errors.empty());
	CHECK(run.result.end == End::Finished);
}

TEST_CASE("Import: DELIMITER, and a last statement without one")
{
	const Run run = RunScript("DELIMITER ;;\nCREATE PROCEDURE p() BEGIN SELECT 1; END;;\nDELIMITER ;\nSELECT 2");
	CHECK(run.executed == std::vector<std::string>{ "CREATE PROCEDURE p() BEGIN SELECT 1; END", "SELECT 2" });
	CHECK(RunScript("SELECT 1;\nDELIMITER ;;").result.end == End::Finished);
	CHECK(RunScript("").result.end == End::Finished);
	CHECK(RunScript("-- only a comment").result.statementCount == 0);
}

TEST_CASE("Import: a script larger than one piece")
{
	std::string script;
	for (int i = 0; i < 20000; i++)
		script += "INSERT INTO t VALUES (" + std::to_string(i) + ", 'text; with semicolon " + std::to_string(i) + "');\n";
	const Run run = RunScript(script);
	REQUIRE(run.executed.size() == 20000);
	CHECK(run.executed.front() == "INSERT INTO t VALUES (0, 'text; with semicolon 0')");
	CHECK(run.executed.back() == "INSERT INTO t VALUES (19999, 'text; with semicolon 19999')");

	// One statement of several megabytes
	const std::string text(5000000, 'x');
	const Run longRun = RunScript("SELECT '" + text + "';\nSELECT 2;");
	REQUIRE(longRun.executed.size() == 2);
	CHECK(longRun.executed[0].size() == text.size() + 9);
}

TEST_CASE("Import: errors end the script or not, as the user chose")
{
	const Run stopped = RunScript("SELECT 1;\nBAD;\nSELECT 3;");
	CHECK(stopped.executed == std::vector<std::string>{ "SELECT 1" });
	REQUIRE(stopped.result.errors.size() == 1);
	CHECK(stopped.result.errors[0] == "boom — BAD");
	CHECK(stopped.result.end == End::StoppedByError);

	const Run all = RunScript("SELECT 1;\nBAD;\nSELECT 3;", false);
	CHECK(all.executed == std::vector<std::string>{ "SELECT 1", "SELECT 3" });
	CHECK(all.result.errorCount == 1);
	CHECK(all.result.end == End::Finished);

	// Nothing makes sense after the connection is gone
	const Run lost = RunScript("SELECT 1;\nLOST;\nSELECT 3;", false);
	CHECK(lost.executed.size() == 1);
	CHECK(lost.result.end == End::StoppedByError);

	// All errors are counted, and some are kept
	std::string script;
	for (int i = 0; i < 300; i++)
		script += "BAD;\n";
	const Run many = RunScript(script, false);
	CHECK(many.result.errorCount == 300);
	CHECK(many.result.errors.size() == ScriptImporter::kMaxKeptErrors);
}

TEST_CASE("Import: a file that was cut off is reported")
{
	const Run run = RunScript("SELECT 1;\nINSERT INTO t VALUES ('half", false);
	CHECK(run.executed.size() == 1);
	CHECK(run.result.end == End::StoppedByError);
	REQUIRE(run.result.errors.size() == 1);
	CHECK(run.result.errors[0].starts_with("The file ends in the middle"));
}

TEST_CASE("Import: other kinds of files")
{
	CHECK(RunScript("\xef\xbb\xbfSELECT 1;").executed == std::vector<std::string>{ "SELECT 1" });
	CHECK_THROWS_WITH(RunScript(std::string("\xff\xfeS\0", 4)), "The file is in UTF-16. Save it as UTF-8 first.");
	CHECK_THROWS_WITH(RunScript("\x1f\x8b\x08"), "The file is compressed. Unpack it first.");
}

TEST_CASE("Import: Stop, and the progress")
{
	std::istringstream stream("SELECT 1;SELECT 2;SELECT 3;SELECT 4;");
	int count = 0;
	std::vector<double> fractions;
	const ImportResult result = ScriptImporter::Run(stream, [&](const std::string&) { count++; }, true,
		[&] { return count == 2; }, [&](const ImportProgress& progress) { fractions.push_back(progress.fraction); });
	CHECK(count == 2);
	CHECK(result.end == End::StoppedByUser);
	CHECK(result.statementCount == 2);
	CHECK(fractions == std::vector<double>{ 0.25, 0.5 });
}

TEST_CASE("Export: a view comes after the views it uses")
{
	FakeServer server;
	server.answers["VERSION()"] = OneRow({ "VERSION_TEXT" }, { "8.0.1" });
	server.answers["SHOW CREATE DATABASE"] = OneRow({ "Create Database" }, { "CREATE DATABASE `s` /*!40100 X */" });
	for (const std::string name : { "a", "b", "c" })
		server.answers["SHOW CREATE VIEW `s`.`" + name + "`"] = OneRow({ "Create View" }, { "CREATE VIEW " + name });
	QueryTable definitions({ "TABLE_NAME", "VIEW_DEFINITION" });
	definitions.AddRow({ "a", "select 1 from `s`.`c`" });
	definitions.AddRow({ "b", "select 1" });
	definitions.AddRow({ "c", "select 1 from `s`.`b`" });
	server.answers["information_schema.VIEWS"] = definitions;

	DumpOptions options;
	for (const char* name : { "a", "b", "c" })
		options.objects.push_back({ "s", name, DumpObject::Kind::View });
	std::ostringstream stream;
	DumpExporter(server, server).Write(stream, options, "now");
	const std::string script = stream.str();
	CHECK(script.find("CREATE DATABASE IF NOT EXISTS `s` /*!40100 X */;") != std::string::npos);
	CHECK(script.find("CREATE VIEW b;") < script.find("CREATE VIEW c;"));
	CHECK(script.find("CREATE VIEW c;") < script.find("CREATE VIEW a;"));
	CHECK(script.ends_with("-- Dump completed\n"));
}

TEST_CASE("Export: code keeps its SQL mode, and gets a delimiter it does not contain")
{
	FakeServer server;
	server.answers["VERSION()"] = OneRow({ "VERSION_TEXT" }, { "8.0.1" });
	server.answers["SHOW CREATE DATABASE"] = OneRow({ "Create Database" }, { "CREATE DATABASE `s`" });
	server.answers["information_schema.ROUTINES"] = OneRow({ "ROUTINE_NAME", "ROUTINE_TYPE" }, { "p", "PROCEDURE" });
	server.answers["SHOW CREATE PROCEDURE"] = OneRow({ "sql_mode", "Create Procedure" },
		{ "ANSI_QUOTES,NO_AUTO_CREATE_USER,STRICT_ALL_TABLES", "CREATE PROCEDURE p() BEGIN SELECT ';;'; END -- end" });
	DumpOptions options;
	options.objects = { { "s", "t" } };
	options.withStructure = options.withData = false;
	options.withRoutines = true;
	std::ostringstream stream;
	DumpExporter(server, server).Write(stream, options, "now");
	CHECK(stream.str().find("SET SQL_MODE='ANSI_QUOTES,STRICT_ALL_TABLES';\n"
		"DELIMITER ;;$\nCREATE PROCEDURE p() BEGIN SELECT ';;'; END -- end\n;;$\nDELIMITER ;\n"
		"SET SQL_MODE='NO_AUTO_VALUE_ON_ZERO';\n") != std::string::npos);

	// The importer finds the same statement again
	const Run run = RunScript(stream.str());
	CHECK(run.result.end == End::Finished);
	CHECK(std::find_if(run.executed.begin(), run.executed.end(), [](const std::string& sql) {
		return sql.starts_with("CREATE PROCEDURE p() BEGIN SELECT ';;'; END");
	}) != run.executed.end());
}

TEST_CASE("Export: the old file stays when the new one fails")
{
	const TempFolder folder;
	const std::filesystem::path path = folder.Path() / "dump.sql";
	DumpOptions options;
	options.objects = { { "s", "t" } };
	FakeServer server;

	// The server shows no definition
	std::ofstream(path) << "old";
	CHECK_THROWS_WITH_AS(DumpExporter(server, server).WriteFile(path, options, "now"),
		doctest::Contains("does not show the definition"), std::runtime_error);
	server.isStopRequested = true;
	server.answers["SHOW CREATE DATABASE"] = OneRow({ "Create Database" }, { "CREATE DATABASE `s`" });
	CHECK_THROWS_AS(DumpExporter(server, server).WriteFile(path, options, "now"), DumpExporter::Stopped);
	std::ifstream file(path);
	std::string text;
	std::getline(file, text);
	CHECK(text == "old");
	CHECK_FALSE(std::filesystem::exists(folder.Path() / "dump.sql.part"));

	CHECK_THROWS_WITH_AS(DumpExporter(server, server).WriteFile(folder.Path() / "none" / "dump.sql", options, "now"),
		doctest::Contains("could not be created"), std::runtime_error);
}
