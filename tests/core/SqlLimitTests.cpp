// Ported from SqlLimitTests.cs in the C# app.
#include <doctest/doctest.h>

#include <optional>

#include "core/sql/SqlLimit.h"

using spyhop::SqlLimit::GetTopLevelLimit;
using spyhop::SqlLimit::HasTopLevelLimit;
using spyhop::SqlLimit::Limit;

TEST_CASE("Limit: a top-level LIMIT is found")
{
	for (const char* sql : {
		"SELECT * FROM t LIMIT 10",
		"select * from t limit 10",
		"SELECT * FROM t LIMIT 5, 10",
		"SELECT * FROM t LIMIT 10 OFFSET 5",
		"SELECT * FROM t ORDER BY id DESC LIMIT 2000",
		"SELECT * FROM (SELECT * FROM t LIMIT 10) x LIMIT 5",
		"SELECT a FROM t1 UNION SELECT a FROM t2 LIMIT 10",
		"SELECT * FROM t\nLIMIT 10",
	}) {
		CAPTURE(sql);
		CHECK(HasTopLevelLimit(sql));
	}
}

TEST_CASE("Limit: a LIMIT only inside parentheses does not count")
{
	for (const char* sql : {
		"SELECT * FROM t",
		"CALL do_something(1, 2)",
		"SELECT * FROM (SELECT * FROM t LIMIT 10) x",
		"WITH c AS (SELECT * FROM t LIMIT 5) SELECT * FROM c",
		"(SELECT a FROM t1 LIMIT 5) UNION (SELECT a FROM t2 LIMIT 5)",
		"SELECT * FROM t WHERE id IN (SELECT id FROM u LIMIT 1)",
	}) {
		CAPTURE(sql);
		CHECK_FALSE(HasTopLevelLimit(sql));
	}
}

TEST_CASE("Limit: the word inside strings, comments, quoted names or longer words does not count")
{
	for (const char* sql : {
		"SELECT 'limit 5' FROM t",
		"SELECT \"LIMIT 5\" FROM t",
		"SELECT * FROM t -- LIMIT 5",
		"SELECT * FROM t # LIMIT 5",
		"SELECT * /* LIMIT 5 */ FROM t",
		"SELECT `limit` FROM t",
		"SELECT limit_count, unlimited FROM t",
	}) {
		CAPTURE(sql);
		CHECK_FALSE(HasTopLevelLimit(sql));
	}
}

TEST_CASE("Limit: unbalanced closing parentheses do not hide a later LIMIT")
{
	CHECK(HasTopLevelLimit("SELECT 1) FROM t LIMIT 5"));
}

TEST_CASE("Limit: an empty statement has no LIMIT")
{
	CHECK_FALSE(HasTopLevelLimit(""));
}

// ---- New in the C++ version ----

TEST_CASE("Limit: the numbers are read in all three forms")
{
	CHECK((GetTopLevelLimit("SELECT * FROM t LIMIT 10") == Limit{ 10, 0 }));
	CHECK((GetTopLevelLimit("SELECT * FROM t LIMIT 5, 10") == Limit{ 10, 5 }));
	CHECK((GetTopLevelLimit("SELECT * FROM t LIMIT 10 OFFSET 5") == Limit{ 10, 5 }));
}

TEST_CASE("Limit: the numbers are not read when they are missing, not plain or not unique")
{
	for (const char* sql : { "SELECT * FROM t", "SELECT * FROM t LIMIT ?", "SELECT * FROM t LIMIT @n", "SELECT * FROM t LIMIT",
			"SELECT * FROM t LIMIT 5,", "SELECT * FROM t LIMIT 5 OFFSET ?", "SELECT * FROM t LIMIT 99999999999999999999",
			"SELECT a FROM t LIMIT 1 UNION SELECT a FROM u LIMIT 2" }) {
		CAPTURE(sql);
		CHECK_FALSE(GetTopLevelLimit(sql).has_value());
	}
}
