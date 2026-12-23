// Ported from ScriptTableReferencesTests.cs, and the parser tests of JoinSuggestionTests.cs and JoinTableSuggesterTests.cs,
// in the C# app.
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "core/sql/JoinContextParser.h"
#include "core/sql/ScriptTableReferences.h"

using namespace spyhop;

namespace {

// "schema.table alias" for every reference, so a test can compare one readable text
std::string
Names(const std::vector<TableReference>& tables)
{
	std::string names;
	for (const TableReference& table : tables) {
		names += names.empty() ? "" : ", ";
		names += (table.schema ? *table.schema + "." : "") + table.table + (table.alias ? " " + *table.alias : "");
	}
	return names;
}


std::string
NamesIn(std::string_view text)
{
	return Names(ScriptTableReferences::Find(text));
}


// The tables in front of a JOIN that waits for its table, or "(none)" when the caret is somewhere else
std::string
TargetNames(std::string_view text)
{
	const auto tables = JoinContextParser::ParseJoinTarget(text);
	return tables ? "[" + Names(*tables) + "]" : "(none)";
}

} // namespace


// ---- Tables of a statement ----

TEST_CASE("Table references: schemas, aliases and backticks are read")
{
	// The case from a bug report: the table is not in the default schema, and the caret is in the WHERE
	CHECK(NamesIn("SELECT * FROM iotx_custom_tables.custom_table_142_9789 WHERE prim")
		== "iotx_custom_tables.custom_table_142_9789");
	CHECK(NamesIn("SELECT * FROM orders") == "orders");
	CHECK(NamesIn("SELECT * FROM `shop`.`my table` AS x") == "shop.my table x");
}

TEST_CASE("Table references: joins and comma lists")
{
	CHECK(NamesIn("SELECT * FROM a o JOIN other.b ON o.id = b.id LEFT JOIN c.d ON d.id = o.id") == "a o, other.b, c.d");
	CHECK(NamesIn("SELECT * FROM a, s.b y, c WHERE a.id = c.id") == "a, s.b y, c");

	// A comma in a value or assignment list is not a table list
	CHECK(NamesIn("SELECT * FROM a WHERE x IN (1, 2)") == "a");
	CHECK(NamesIn("UPDATE s.a SET x = 1, y = 2") == "s.a");
}

TEST_CASE("Table references: UPDATE, INSERT INTO and TABLE statements are read")
{
	CHECK(NamesIn("UPDATE s.a SET x = 1") == "s.a");
	CHECK(NamesIn("INSERT INTO s.a (x, y) VALUES (1, 2)") == "s.a");
	CHECK(NamesIn("ALTER TABLE s.a ADD COLUMN z INT") == "s.a");
}

TEST_CASE("Table references: every statement and subquery counts, comments and strings do not")
{
	CHECK(NamesIn("SELECT * FROM s.a;\nSELECT * FROM t.b WHERE id IN (SELECT id FROM u.c)") == "s.a, t.b, u.c");
	CHECK(NamesIn("SELECT 'FROM x.y' -- FROM p.q\n /* JOIN m.n */ FROM live.t") == "live.t");
	CHECK(NamesIn("SELECT * FROM s.a FOR UPDATE") == "s.a");
}

TEST_CASE("Table references: a half-typed name gives no schema")
{
	const auto references = ScriptTableReferences::Find("SELECT * FROM shop.");
	REQUIRE(references.size() == 1);
	CHECK_FALSE(references[0].schema.has_value());
}

TEST_CASE("Table references: text without a table gives an empty list")
{
	for (const char* text : {
		"",
		"   ",
		"SELECT 1",
		"SELECT * FROM ",
	}) {
		CAPTURE(text);
		CHECK(ScriptTableReferences::Find(text).empty());
	}
}

// ---- A JOIN that waits for its condition ----

TEST_CASE("Join context: the caret right behind the joined table")
{
	const auto touching = JoinContextParser::Parse("SELECT * FROM `gaga` JOIN bubu");
	REQUIRE(touching.has_value());
	CHECK(Names(touching->earlierTables) == "gaga");
	CHECK(Names({ touching->joiningTable }) == "bubu");
	CHECK(touching->needsLeadingSpace);

	const auto behindSpace = JoinContextParser::Parse("SELECT * FROM gaga JOIN bubu ");
	REQUIRE(behindSpace.has_value());
	CHECK_FALSE(behindSpace->needsLeadingSpace);
}

TEST_CASE("Join context: aliases, schemas and backticks are read")
{
	const auto aliases = JoinContextParser::Parse("SELECT * FROM gaga g JOIN bubu AS b ");
	REQUIRE(aliases.has_value());
	CHECK(Names(aliases->earlierTables) == "gaga g");
	CHECK(Names({ aliases->joiningTable }) == "bubu b");
	CHECK(aliases->joiningTable.Qualifier() == "b");

	const auto schemas = JoinContextParser::Parse("SELECT * FROM shop.`my table` JOIN `other`.`bubu` x ");
	REQUIRE(schemas.has_value());
	CHECK(Names(schemas->earlierTables) == "shop.my table");
	CHECK(Names({ schemas->joiningTable }) == "other.bubu x");

	// An alias that may still be half typed gives no context
	CHECK_FALSE(JoinContextParser::Parse("SELECT * FROM gaga g JOIN bubu b").has_value());
}

TEST_CASE("Join context: which earlier tables count")
{
	const std::pair<const char*, const char*> cases[] = {
		// Comments and strings with join words are ignored
		{ "SELECT 'FROM x JOIN y' FROM gaga -- JOIN fake\n /* JOIN other */ JOIN bubu ", "gaga" },
		// Inside a subquery the outer table does not count
		{ "SELECT * FROM a WHERE id IN (SELECT id FROM gaga JOIN bubu ", "gaga" },
		// A closed sibling subquery does not leak its table
		{ "SELECT (SELECT 1 FROM x), (SELECT 1 FROM gaga JOIN bubu ", "gaga" },
		// A derived table is not a table we know
		{ "SELECT * FROM (SELECT * FROM a JOIN b) t JOIN bubu ", "" },
		// Only the current statement
		{ "SELECT * FROM old JOIN other;\nSELECT * FROM gaga JOIN bubu ", "gaga" },
		// Comma lists and several joins
		{ "SELECT * FROM a, b JOIN c ", "a, b" },
		{ "SELECT * FROM a JOIN b ON a.id = b.a_id LEFT OUTER JOIN c ", "a, b" },
	};
	for (const auto& [text, expected] : cases) {
		CAPTURE(text);
		const auto context = JoinContextParser::Parse(text);
		REQUIRE(context.has_value());
		CHECK(Names(context->earlierTables) == expected);
	}
}

TEST_CASE("Join context: none anywhere else")
{
	for (const char* text : {
		"SELECT * FROM gaga JOIN bubu ON gaga.bubu_id = bubu.id",
		"SELECT * FROM gaga JOIN bubu USING (id)",
		"SELECT * FROM gaga CROSS JOIN bubu ",
		"SELECT * FROM gaga NATURAL LEFT JOIN bubu ",
		"SELECT * FROM gaga ",
		"SELECT * FROM gaga JOIN ",
		"SELECT * FROM gaga, bubu ",
		"SELECT * FROM gaga JOIN (SELECT 1) x ",
		"SELECT 1",
		"",
	}) {
		CAPTURE(text);
		CHECK_FALSE(JoinContextParser::Parse(text).has_value());
	}
}

// ---- A JOIN that waits for its table ----

TEST_CASE("Join target: the tables in front of a finished JOIN keyword")
{
	CHECK(TargetNames("SELECT * FROM orders JOIN ") == "[orders]");
	CHECK(TargetNames("SELECT * FROM orders AS o LEFT OUTER JOIN ") == "[orders o]");
	CHECK(TargetNames("SELECT * FROM orders CROSS JOIN\n") == "[orders]");
	CHECK(TargetNames("SELECT * FROM a JOIN b ON a.id = b.a_id JOIN ") == "[a, b]");
	CHECK(TargetNames("SELECT * FROM old;\nSELECT * FROM gaga JOIN ") == "[gaga]");
	CHECK(TargetNames("SELECT * FROM a WHERE id IN (SELECT id FROM gaga JOIN ") == "[gaga]");
	CHECK(TargetNames("SELECT * FROM (SELECT 1) x JOIN ") == "[]");
}

TEST_CASE("Join target: none anywhere else")
{
	for (const char* text : {
		"SELECT * FROM orders JOIN",
		"SELECT * FROM orders ",
		"SELECT * FROM orders JOIN customers ",
		"SELECT * FROM orders JOIN cu",
		"SELECT * FROM orders -- JOIN\n",
		"SELECT 'JOIN ' ",
		"SELECT * FROM orders JOIN customers ON 1 = 1 ",
		"",
	}) {
		CAPTURE(text);
		CHECK(TargetNames(text) == "(none)");
	}
}
