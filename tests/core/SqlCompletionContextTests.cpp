// Ported from SqlCompletionContextTests.cs in the C# app.
#include <doctest/doctest.h>

#include <string>

#include "core/sql/SqlCompletionContext.h"

using namespace spyhop::SqlCompletionContext;

namespace {

// From a bug report: the second query must not see the first query's table
const std::string kTwoQueries =
	"select * from errors_log where id>0 order by id desc;\n\nSELECT * FROM views_flow_nodes_tbl WHERE ";

} // namespace


TEST_CASE("Context: the start of a script or of a statement is recognised")
{
	for (const char* text : {
		"",
		"   \r\n  ",
		"SELECT * FROM errors_log;",
		"SELECT * FROM errors_log;\r\n\r\n",
		"SELECT 1; SELECT 2;  ",
	}) {
		CAPTURE(text);
		CHECK(IsStatementStart(text));
	}
}

TEST_CASE("Context: inside a statement is not a statement start")
{
	for (const char* text : {
		"SELECT * FROM errors_log WHERE ",
		"SELECT ",
		"SELECT * FROM errors_log ",
		"SELECT 1; SELECT ",
	}) {
		CAPTURE(text);
		CHECK_FALSE(IsStatementStart(text));
	}
}

TEST_CASE("Context: a semicolon inside a string or name does not end the statement")
{
	CHECK_FALSE(IsStatementStart("SELECT * FROM t WHERE a = 'x;' "));
	CHECK_FALSE(IsStatementStart("SELECT * FROM `odd;name` WHERE "));
}

TEST_CASE("Context: comments do not count as statement text")
{
	// A comment after the ";" leaves the caret at the start of the next statement
	CHECK(IsStatementStart("SELECT 1;\n-- the next query\n"));
	CHECK(IsStatementStart("SELECT 1; /* the next query */ "));

	// A ";" written inside a comment does not end the current one
	CHECK_FALSE(IsStatementStart("SELECT * FROM t -- done;\nWHERE "));
}

TEST_CASE("Context: the caret statement in a script with two queries")
{
	CHECK(GetStatementText(kTwoQueries, kTwoQueries.size()) == "SELECT * FROM views_flow_nodes_tbl WHERE");
	CHECK(GetStatementText(kTwoQueries, kTwoQueries.find("id>0")) == "select * from errors_log where id>0 order by id desc");
}

TEST_CASE("Context: the part after the caret belongs to the statement")
{
	const std::string script = "SELECT 1; SELECT  FROM orders; SELECT 3";
	const size_t caret = script.find("SELECT  FROM") + 7;
	CHECK(GetStatementText(script, caret) == "SELECT  FROM orders");
}

TEST_CASE("Context: a caret at a semicolon")
{
	// In front of it: still the statement the semicolon ends
	const std::string before = "SELECT * FROM t WHERE ;SELECT 2";
	CHECK(GetStatementText(before, before.find(';')) == "SELECT * FROM t WHERE");

	// Right behind it at the very end: nothing has been typed yet, so there is no statement
	const std::string atEnd = "SELECT * FROM errors_log;";
	CHECK(GetStatementText(atEnd, atEnd.size()) == "");

	// Right behind it in front of another statement: that one begins at the caret
	const std::string beforeNext = "SELECT 1;SELECT 2";
	CHECK(GetStatementText(beforeNext, beforeNext.find(';') + 1) == "SELECT 2");
}

TEST_CASE("Context: a caret in blank space has no statement")
{
	for (const std::string script : {
		"SELECT * FROM errors_log;\n\n",
		"SELECT * FROM errors_log;   ",
		"SELECT * FROM errors_log; -- done\n",
		"",
		"   ",
	}) {
		CAPTURE(script);
		CHECK(GetStatementText(script, script.size()) == "");
	}

	const std::string between = "SELECT 1;\n\n\nSELECT 2";
	CHECK(GetStatementText(between, between.find("\n\n\n") + 2) == "");
}

TEST_CASE("Context: a semicolon in a string or comment does not split the statement")
{
	const std::string script = "SELECT * FROM a;SELECT ';' AS x /* ; */ FROM b WHERE ";
	CHECK(GetStatementText(script, script.size()) == "SELECT ';' AS x /* ; */ FROM b WHERE");
}

TEST_CASE("Context: a stored routine with a custom delimiter is one statement")
{
	const std::string script = "SELECT * FROM other;\nDELIMITER //\nCREATE PROCEDURE p() BEGIN SELECT * FROM t; SELECT 1; END//\n"
		"DELIMITER ;\n";

	// The caret is inside the routine body, behind one of its own semicolons
	const std::string statement = GetStatementText(script, script.find("SELECT 1"));
	CHECK(statement.starts_with("CREATE PROCEDURE p()"));
	CHECK(statement.find("FROM t;") != std::string::npos);
	CHECK(statement.find("other") == std::string::npos);
}

TEST_CASE("Context: a caret behind the script counts as its end")
{
	CHECK(GetStatementText("SELECT 1", 500) == "SELECT 1");
	CHECK(GetStatementText("SELECT 1", 0) == "SELECT 1");
}

TEST_CASE("Context: right behind WHERE, AND, OR or a join ON")
{
	for (const char* text : {
		"SELECT * FROM errors_log WHERE ",
		"select * from errors_log where ",
		"SELECT * FROM errors_log\nWHERE\n",
		"SELECT 1; SELECT * FROM t WHERE ",
		"SELECT * FROM t WHERE\t",
		"SELECT * FROM errors_log WHERE a = 1 AND ",
		"SELECT * FROM errors_log WHERE a = 1 and ",
		"SELECT * FROM errors_log WHERE a = 1 OR ",
		"SELECT * FROM errors_log WHERE a = 1 or\n",
		"SELECT * FROM a JOIN b ON ",
		"SELECT * FROM a JOIN b ON a.id = b.id AND ",
		"SELECT * FROM a LEFT JOIN b on ",
		"SELECT * FROM t WHERE a BETWEEN 1 AND 2 AND ",
		"SELECT * FROM t WHERE a BETWEEN 1 AND 2 OR ",
		"SELECT 1; SELECT * FROM t WHERE a = 1 AND ",
	}) {
		CAPTURE(text);
		CHECK(IsRightAfterConditionKeyword(text));
	}
}

TEST_CASE("Context: not right behind a condition keyword")
{
	for (const char* text : {
		// OR and ON that do not start a condition
		"CREATE OR ",
		"create or ",
		"SELECT 1; CREATE OR ",
		"INSERT INTO t (a) VALUES (1) ON ",
		"CREATE INDEX idx ON ",
		"SELECT * FROM a JOIN b ON a.id = b.id; INSERT INTO t (a) VALUES (1) ON ",
		"CREATE TABLE t (a INT, FOREIGN KEY (a) REFERENCES p (id) ON ",
		// The AND of a BETWEEN is followed by a value
		"SELECT * FROM t WHERE a BETWEEN ",
		"SELECT * FROM t WHERE a BETWEEN 1 AND ",
		"SELECT * FROM t WHERE a NOT BETWEEN 1 AND ",
		"SELECT * FROM t WHERE a = 1 AND b BETWEEN 1 AND ",
		// Still being typed, or not a keyword
		"SELECT * FROM t WHERE a = 1 AND",
		"SELECT * FROM t WHERE a = 1 OR",
		"SELECT * FROM a JOIN b ON",
		"SELECT * FROM t WHERE a = 1 ANDROID ",
		"SELECT * FROM t WHERE a = `and` ",
		"SELECT * FROM t;",
		"SELECT * FROM t; ",
		"",
		"SELECT * FROM errors_log WHERE",
		"SELECT * FROM errors_log ",
		"SELECT * FROM errors_log WHERE id = 1 ",
		"SELECT * FROM errors_log WHERE id ",
		"SELECT * FROM errors_log WHEREVER ",
		"SELECT * FROM `where` ",
		// Inside a string or a comment
		"SELECT * FROM t WHERE a = 'x WHERE ",
		"SELECT * FROM t -- WHERE \n",
		"SELECT * FROM t /* WHERE */ ",
		"SELECT * FROM t WHERE a = 'x AND ",
	}) {
		CAPTURE(text);
		CHECK_FALSE(IsRightAfterConditionKeyword(text));
	}
}

TEST_CASE("Context: right behind FROM")
{
	for (const char* text : {
		"SELECT * FROM ",
		"select * from ",
		"SELECT *\nFROM\n",
		"DELETE FROM ",
		"INSERT INTO t SELECT * FROM ",
		"SELECT 1; SELECT * FROM ",
		"SELECT * FROM (SELECT a FROM ",
		"SELECT * FROM t WHERE a IN (SELECT a FROM ",
		"SELECT TRIM(x) FROM ",
		"SELECT EXTRACT(YEAR FROM d), TRIM(x FROM y) FROM ",
		"SELECT EXTRACT(YEAR FROM (SELECT d FROM ",
	}) {
		CAPTURE(text);
		CHECK(IsRightAfterFrom(text));
	}
}

TEST_CASE("Context: not right behind a FROM that expects a table")
{
	for (const char* text : {
		// Followed by a value
		"SELECT EXTRACT(YEAR FROM ",
		"SELECT extract(year from ",
		"SELECT TRIM(BOTH 'x' FROM ",
		"SELECT TRIM(x FROM ",
		"SELECT SUBSTRING(a FROM ",
		"SELECT substr(a from ",
		"SELECT 1 FROM t WHERE a = EXTRACT(DAY FROM ",
		"SELECT COALESCE(EXTRACT(DAY FROM ",
		// Anywhere else
		"",
		"SELECT * FROM",
		"SELECT * FROM errors_log ",
		"SELECT * FROM errors_log JOIN ",
		"SELECT * FROM ;",
		"SELECT * FROM; ",
		"SELECT * FROM `from` ",
		"SELECT * FROM t WHERE a = 'x FROM ",
		"SELECT * -- FROM \n",
		"SELECT * /* FROM */ ",
	}) {
		CAPTURE(text);
		CHECK_FALSE(IsRightAfterFrom(text));
	}
}


TEST_CASE("Completion context: inside a comment")
{
	using spyhop::SqlCompletionContext::IsInsideComment;
	CHECK(IsInsideComment("-- note", 7));
	CHECK(IsInsideComment("# note\nSELECT 1", 3));
	CHECK_FALSE(IsInsideComment("# note\nSELECT 1", 7));
	CHECK(IsInsideComment("SELECT /* a", 11));
	CHECK(IsInsideComment("SELECT /* a */ 1", 10));
	CHECK_FALSE(IsInsideComment("SELECT /* a */ 1", 14));
	CHECK_FALSE(IsInsideComment("SELECT '-- text' ", 12));
	CHECK_FALSE(IsInsideComment("SELECT 1", 8));
	CHECK_FALSE(IsInsideComment("", 0));
}
