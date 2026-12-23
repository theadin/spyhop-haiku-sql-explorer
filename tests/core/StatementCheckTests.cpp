#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "core/sql/DataChangeStatement.h"
#include "core/sql/ObjectTemplates.h"
#include "core/sql/SqlStatementCheck.h"
#include "core/store/TextFile.h"

using namespace spyhop;

namespace {

std::vector<std::string>
Keys(const std::string&, const std::string& table)
{
	return table == "nokey" ? std::vector<std::string>() : std::vector<std::string>{ "id" };
}


std::vector<RiskyStatement>
Find(const char* script)
{
	return FindRiskyChanges(SqlStatementSplitter::Split(script), "shop", Keys);
}


bool
Contains(const std::string& text, const char* wanted)
{
	return text.find(wanted) != std::string::npos;
}

} // namespace


TEST_CASE("ParseDataChange: other statements are no data changes")
{
	for (const char* sql : {
		"SELECT * FROM bubu",
		"INSERT INTO bubu VALUES (1)",
		"DROP TABLE bubu",
		"",
	}) {
		CAPTURE(sql);
		CHECK_FALSE(ParseDataChange(sql));
	}
}


TEST_CASE("ParseDataChange: what is read from UPDATE and DELETE")
{
	const auto update = ParseDataChange("UPDATE bubu SET name = 'x'");
	REQUIRE(update);
	CHECK(update->kind == DataChange::Kind::Update);
	CHECK(update->table == "bubu");
	CHECK_FALSE(update->schema);
	CHECK_FALSE(update->hasWhere);

	const auto remove = ParseDataChange("DELETE FROM `shop`.`orders` WHERE id = 5");
	REQUIRE(remove);
	CHECK(remove->kind == DataChange::Kind::Delete);
	CHECK(remove->schema == "shop");
	CHECK(remove->table == "orders");
	CHECK(remove->hasWhere);

	// A WHERE inside a subquery is not the WHERE of the statement
	CHECK_FALSE(ParseDataChange("UPDATE bubu SET x = (SELECT MAX(x) FROM gaga WHERE id = 1)")->hasWhere);

	// These commas do not separate tables
	CHECK(ParseDataChange("UPDATE bubu SET a = 1, b = 2 WHERE id = 1")->table == "bubu");
	CHECK(ParseDataChange("DELETE FROM bubu ORDER BY a, b LIMIT 5")->table == "bubu");
}


TEST_CASE("ParseDataChange: statements with several tables name no single one")
{
	for (const char* sql : {
		"UPDATE a JOIN b ON a.id = b.a_id SET a.x = 1 WHERE b.y = 2",
		"UPDATE a, b SET a.x = b.y WHERE a.id = b.id",
		"DELETE a FROM a JOIN b ON a.id = b.a_id WHERE b.y = 2",
		"DELETE FROM a USING a JOIN b ON a.id = b.a_id WHERE b.y = 2",
	}) {
		CAPTURE(sql);
		const auto change = ParseDataChange(sql);
		REQUIRE(change);
		CHECK_FALSE(change->table);
		CHECK(change->hasWhere);
	}
}


TEST_CASE("DataChange: whether the WHERE uses the primary key")
{
	struct Case { const char* sql; bool expected; };
	for (const auto& [sql, expected] : std::initializer_list<Case>{
		{ "UPDATE t SET a = 1 WHERE id = 5", true },
		{ "UPDATE t SET a = 1 WHERE `ID` = 5", true },
		{ "UPDATE t SET a = 1 WHERE t.id = 5", true },
		{ "UPDATE t SET a = 1 WHERE 5 = id", true },
		{ "UPDATE t SET a = 1 WHERE id IN (1, 2, 3)", true },
		{ "UPDATE t SET a = 1 WHERE id = 5 AND name = 'x'", true },
		{ "UPDATE t SET a = 1 WHERE id = 5 LIMIT 1", true },
		{ "UPDATE t SET a = 1 WHERE name = 'x'", false },
		{ "UPDATE t SET a = 1 WHERE id > 5", false },
		{ "UPDATE t SET a = 1 WHERE id >= 5", false },
		{ "UPDATE t SET a = 1 WHERE id <> 5", false },
		{ "UPDATE t SET a = 1 WHERE id != 5", false },
		{ "UPDATE t SET a = 1 WHERE 5 <= id", false },
		{ "UPDATE t SET a = 1 WHERE id = 5 OR name = 'x'", false },
		{ "UPDATE t SET a = 1 WHERE name = 'id = 5'", false },
		{ "UPDATE t SET a = 1 WHERE user_id = 5", false },
	}) {
		CAPTURE(sql);
		CHECK(ParseDataChange(sql)->WhereCoversKey({ "id" }) == expected);
	}
	CHECK(ParseDataChange("DELETE FROM t WHERE a = 1 AND b = 2")->WhereCoversKey({ "a", "b" }));
	CHECK_FALSE(ParseDataChange("DELETE FROM t WHERE a = 1")->WhereCoversKey({ "a", "b" }));
}


TEST_CASE("FindRiskyChanges: what is reported")
{
	CHECK(Find("SELECT * FROM t; UPDATE t SET a = 1 WHERE id = 3; DELETE FROM t WHERE id IN (1, 2); INSERT INTO t VALUES (1);")
		.empty());

	const auto risky = Find("DELETE FROM t; UPDATE t SET a = 1 WHERE name = 'x'; SELECT 1;");
	REQUIRE(risky.size() == 2);
	CHECK(Contains(risky[0].reason, "no WHERE"));
	CHECK(Contains(risky[1].reason, "primary key (id)"));

	const auto withoutKey = Find("UPDATE nokey SET a = 1 WHERE a = 2");
	REQUIRE(withoutKey.size() == 1);
	CHECK(Contains(withoutKey[0].reason, "no primary key"));
	CHECK(Find("UPDATE a JOIN b ON a.id = b.a_id SET a.x = 1 WHERE b.y = 2").size() == 1);
}


TEST_CASE("FindRiskyChanges: the schema a table is looked up in")
{
	std::vector<std::string> schemas;
	const auto statements = SqlStatementSplitter::Split(
		"USE other; UPDATE t SET a = 1 WHERE id = 1; UPDATE x.t SET a = 1 WHERE id = 1");
	const auto risky = FindRiskyChanges(statements, "shop", [&](const std::string& schema, const std::string&) {
		schemas.push_back(schema);
		return std::vector<std::string>{ "id" };
	});
	CHECK(risky.empty());
	CHECK(schemas == std::vector<std::string>{ "other", "x" });

	// A lookup that fails is no reason for a warning
	CHECK(FindRiskyChanges(SqlStatementSplitter::Split("UPDATE t SET a = 1 WHERE name = 'x'"), "shop",
		[](const std::string&, const std::string&) -> std::vector<std::string> { throw std::runtime_error("no connection"); })
		.empty());
}


TEST_CASE("SqlStatementCheck: SELECT or not")
{
	for (const char* sql : {
		"SELECT * FROM bubu",
		"  select 1",
		"-- a comment\nSELECT * FROM bubu",
		"/* a comment */ SELECT 1",
		"(SELECT 1) UNION (SELECT 2)",
		"WITH x AS (SELECT 1) SELECT * FROM x",
		"",
		"-- only a comment",
		"WITH x AS (SELECT 'delete me' AS a) SELECT * FROM x",
	}) {
		CAPTURE(sql);
		CHECK(SqlStatementCheck::IsSelectOnly(sql));
	}
	for (const char* sql : {
		"INSERT INTO bubu VALUES (1)",
		"update bubu set a = 1",
		"DELETE FROM bubu",
		"DROP TABLE bubu",
		"TRUNCATE bubu",
		"CALL do_something()",
		"USE shop",
		"WITH x AS (SELECT 1) DELETE FROM bubu WHERE id IN (SELECT * FROM x)",
		"-- comment\nDROP TABLE bubu",
	}) {
		CAPTURE(sql);
		CHECK_FALSE(SqlStatementCheck::IsSelectOnly(sql));
	}

	const auto found = SqlStatementCheck::FindNonSelect(
		SqlStatementSplitter::Split("SELECT 1; UPDATE a SET b = 1; SELECT 2; DROP TABLE c;"));
	REQUIRE(found.size() == 2);
	CHECK(found[0].text == "UPDATE a SET b = 1");
	CHECK(found[1].text == "DROP TABLE c");
}


TEST_CASE("SqlStatementCheck: one SELECT and nothing else")
{
	for (const char* sql : {
		"SELECT * FROM `shop`.`orders`",
		"SELECT * FROM `shop`.`orders` WHERE id = 5 LIMIT 1000",
		"SELECT * FROM `shop`.`orders` WHERE note = 'a;b' LIMIT 10",
		"SELECT * FROM `shop`.`orders` WHERE id = 5;",
		"SELECT * FROM `shop`.`orders` WHERE id = 5 /* a plain comment */ LIMIT 10",
		"SELECT * FROM `shop`.`orders` WHERE note = '1; DELETE FROM orders' LIMIT 10",
	}) {
		CAPTURE(sql);
		CHECK(SqlStatementCheck::IsSingleSelect(sql));
	}
	for (const char* sql : {
		"SELECT * FROM `shop`.`orders` WHERE 1=1; DELETE FROM orders WHERE id > 0 LIMIT 1000",
		"SELECT * FROM `shop`.`orders` WHERE 1=1; DROP TABLE orders",
		"SELECT * FROM `shop`.`orders` WHERE 1=1;\nUPDATE orders SET paid = 1",
		"SELECT * FROM `shop`.`orders` WHERE 1=1; DELIMITER //",
		"SELECT * FROM `shop`.`orders` WHERE 1=1 /*! ; DROP TABLE orders */",
		"SELECT * FROM `shop`.`orders` /*!50000 WHERE 1=1 */",
		"DELETE FROM `shop`.`orders`",
		"",
	}) {
		CAPTURE(sql);
		CHECK_FALSE(SqlStatementCheck::IsSingleSelect(sql));
	}
}


TEST_CASE("SqlStatementCheck: one statement of any kind")
{
	for (const char* sql : {
		"SELECT 1",
		"SELECT 1;",
		"  UPDATE a SET b = 1 WHERE id = 2  ;  ",
		"DELETE FROM a WHERE note = 'x; y'",
	}) {
		CAPTURE(sql);
		CHECK(SqlStatementCheck::IsSingleStatement(sql));
	}
	for (const char* sql : {
		"SELECT 1; DROP TABLE x",
		"SELECT 1;\nSELECT 2;",
		"SELECT 1 /*! ; DROP TABLE x */",
		"SELECT 1; -- trailing comment",
		"-- only a comment",
		"",
	}) {
		CAPTURE(sql);
		CHECK_FALSE(SqlStatementCheck::IsSingleStatement(sql));
	}
}


TEST_CASE("SqlStatementCheck: statements that change the structure")
{
	for (const char* sql : {
		"CREATE TABLE t (id INT)",
		"create table t (id int)",
		"ALTER TABLE t ADD COLUMN name VARCHAR(20)",
		"DROP TABLE t",
		"DROP VIEW IF EXISTS v",
		"RENAME TABLE a TO b",
		"CREATE DATABASE shop",
		"CREATE INDEX ix ON t (id)",
		"  \n\t DROP TABLE t",
		"-- remove it\nDROP TABLE t",
		"/* remove it */ DROP TABLE t",
		"# remove it\nCREATE TABLE t (id INT)",
	}) {
		CAPTURE(sql);
		CHECK(SqlStatementCheck::ChangesStructure(sql));
	}
	for (const char* sql : {
		"SELECT * FROM t",
		"INSERT INTO t VALUES (1)",
		"UPDATE t SET a = 1",
		"DELETE FROM t",
		"TRUNCATE TABLE t",
		"USE shop",
		"SHOW TABLES",
		"",
		"   ",
		"-- DROP TABLE t",
		"DROPPED_TABLES_REPORT",
	}) {
		CAPTURE(sql);
		CHECK_FALSE(SqlStatementCheck::ChangesStructure(sql));
	}
}


TEST_CASE("SqlStatementCheck: what EXPLAIN works with")
{
	CHECK(SqlStatementCheck::CanExplain("-- note\nselect 1"));
	CHECK(SqlStatementCheck::CanExplain("WITH x AS (SELECT 1) SELECT * FROM x"));
	CHECK_FALSE(SqlStatementCheck::CanExplain("DROP TABLE t"));
	CHECK_FALSE(SqlStatementCheck::CanExplain(""));
}


TEST_CASE("SqlRunTarget: the statement the caret is in")
{
	const std::string script = "SELECT 1;\nSELECT 2;\nSELECT 3;";
	struct Case { size_t caret; const char* sql; size_t start; };
	for (const auto& [caret, sql, start] : std::initializer_list<Case>{
			{ 0, "SELECT 1", 0 }, { 5, "SELECT 1", 0 }, { 9, "SELECT 1", 0 }, { 10, "SELECT 2", 10 },
			{ 14, "SELECT 2", 10 }, { 25, "SELECT 3", 20 }, { 29, "SELECT 3", 20 } }) {
		CAPTURE(caret);
		const auto target = SqlRunTarget::Find(script, caret, caret, caret);
		REQUIRE(target);
		CHECK(target->sql == sql);
		CHECK(target->start == start);
	}

	// A comment in front of a statement is not part of it
	const std::string commented = "-- the first one\nSELECT 1;\n/* second */ SELECT 2;";
	const auto second = SqlRunTarget::Find(commented, 40, 40, 40);
	CHECK(commented.substr(second->start, second->sql.size()) == "SELECT 2");

	for (const char* empty : { "", "   \n  ", "-- only a comment" })
		CHECK_FALSE(SqlRunTarget::Find(empty, 0, 0, 0));
}


TEST_CASE("SqlRunTarget: a selection")
{
	const std::string script = "SELECT 1;\nSELECT 2;\nSELECT 3;";
	const auto selected = SqlRunTarget::Find(script, 25, 10, 25);
	CHECK(selected->sql == "SELECT 2;\nSELEC");
	CHECK(selected->start == 10);

	// Blanks only do not count as a selection
	CHECK(SqlRunTarget::Find(script, 14, 9, 10)->sql == "SELECT 2");
}


TEST_CASE("ObjectTemplates: each is one CREATE statement with the schema quoted")
{
	for (const std::string& sql : { ObjectTemplates::View("a`b"), ObjectTemplates::Procedure("a`b"),
			ObjectTemplates::Function("a`b"), ObjectTemplates::Event("a`b"), ObjectTemplates::Table("a`b") }) {
		CAPTURE(sql);
		const auto statements = SqlStatementSplitter::Split(sql);
		REQUIRE(statements.size() == 1);
		CHECK(statements[0].text.starts_with("CREATE"));
		CHECK_FALSE(Contains(sql, "OR REPLACE"));
		CHECK(Contains(sql, "`a``b`.`new_"));
	}
}


TEST_CASE("TextFile: reading and writing")
{
	const std::filesystem::path folder = std::filesystem::temp_directory_path() / "spyhop-textfile-test";
	std::filesystem::create_directories(folder);
	const auto put = [&](std::string_view content) {
		std::ofstream(folder / "file.sql", std::ios::binary).write(content.data(), content.size());
		return TextFile::Read(folder / "file.sql");
	};

	CHECK(put("SELECT 'größe';\r\n").text == "SELECT 'größe';\r\n");
	CHECK(put("").text == "");
	CHECK(put("\xEF\xBB\xBFSELECT 1").text == "SELECT 1");
	CHECK_FALSE(put(std::string_view("\x89PNG\0\0", 6)).text);
	CHECK(Contains(put(std::string_view("\xFF\xFES\0", 4)).error, "UTF-16"));
	CHECK_FALSE(TextFile::Read(folder / "missing.sql").error.empty());
	CHECK_FALSE(TextFile::Read(folder).text);

	CHECK_FALSE(TextFile::Write(folder / "written.sql", "SELECT 2;"));
	CHECK(TextFile::Read(folder / "written.sql").text == "SELECT 2;");
	CHECK(TextFile::Write(folder / "no" / "folder.sql", "x"));
	std::filesystem::remove_all(folder);
}
