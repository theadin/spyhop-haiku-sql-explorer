// Ported from SqlTableNameLocatorTests.cs in the C# app.
#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <utility>

#include "core/sql/SqlTableNameLocator.h"

using namespace spyhop;

namespace {

// The "|" in the sample marks the position. Returns "schema.table" (or just "table") found there, or "(none)".
std::string
NameAt(std::string text)
{
	const size_t offset = text.find('|');
	text.erase(offset, 1);
	const auto name = SqlTableNameLocator::Find(text, offset);
	if (!name)
		return "(none)";
	return (name->schema ? *name->schema + "." : "") + name->table;
}

} // namespace


TEST_CASE("Table name: a name under the position is found")
{
	const std::pair<const char*, const char*> cases[] = {
		{ "SELECT * FROM ord|ers WHERE id = 1", "orders" },
		{ "SELECT * FROM |orders", "orders" },
		{ "SELECT * FROM orders|", "orders" },
		{ "SELECT * FROM orders| WHERE id = 1", "orders" },
		{ "SELECT * FROM `my ta|ble`", "my table" },
		{ "SELECT * FROM `a``b|`", "a`b" },
	};
	for (const auto& [text, expected] : cases) {
		CAPTURE(text);
		CHECK(NameAt(text) == expected);
	}
}

TEST_CASE("Table name: the schema in front of the name is part of the answer")
{
	const std::pair<const char*, const char*> cases[] = {
		{ "SELECT * FROM shop.ord|ers", "shop.orders" },
		{ "SELECT * FROM `shop`.`ord|ers`", "shop.orders" },
		{ "SELECT * FROM shop.`my ta|ble`", "shop.my table" },
	};
	for (const auto& [text, expected] : cases) {
		CAPTURE(text);
		CHECK(NameAt(text) == expected);
	}
}

TEST_CASE("Table name: the schema part of a qualified name is a name of its own")
{
	CHECK(NameAt("SELECT * FROM sh|op.orders") == "shop");
}

TEST_CASE("Table name: a name that is not touching the dot has no schema")
{
	CHECK(NameAt("SELECT a. orders| FROM x") == "orders");
}

TEST_CASE("Table name: nothing is found in comments and strings")
{
	for (const char* text : {
		"SELECT * FROM orders; -- the ord|ers table",
		"SELECT * FROM orders; # the ord|ers table",
		"SELECT * /* the ord|ers table */ FROM t2",
		"SELECT * FROM t WHERE name = 'ord|ers'",
		"SELECT * FROM t WHERE name = \"ord|ers\"",
	}) {
		CAPTURE(text);
		CHECK(NameAt(text) == "(none)");
	}
}

TEST_CASE("Table name: nothing is found between names")
{
	for (const char* text : {
		"SELECT *| FROM orders",
		"SELECT * FROM orders ,| x",
		"|",
	}) {
		CAPTURE(text);
		CHECK(NameAt(text) == "(none)");
	}
}

TEST_CASE("Table name: start and length cover the name with its backticks but not the schema")
{
	const std::string text = "SELECT * FROM `shop`.`my table` x";
	const auto name = SqlTableNameLocator::Find(text, text.find("my"));

	REQUIRE(name.has_value());
	CHECK(text.substr(name->start, name->length) == "`my table`");
}

TEST_CASE("Table name: a name behind a string with a quote inside is still found")
{
	CHECK(NameAt("SELECT 'it''s' FROM ord|ers") == "orders");
}
