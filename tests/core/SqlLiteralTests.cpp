// Ported from SqlLiteralTests.cs in the C# app. The tests of number, date and time formatting are left out, because the
// driver returns those values as the text the server wrote.
#include <doctest/doctest.h>

#include <string>
#include <utility>

#include "core/sql/SqlIdentifier.h"
#include "core/sql/SqlLiteral.h"

using namespace spyhop;

TEST_CASE("Literal: strings are quoted and escaped")
{
	CHECK(SqlLiteral::Quote("it's a \\ \n test") == "'it\\'s a \\\\ \\n test'");
}

TEST_CASE("Literal: an escaped expression default is turned back into the written SQL")
{
	// The first text is the COLUMN_DEFAULT that MySQL 8.0.19 reported for a column created with DEFAULT (expression)
	const std::pair<const char*, const char*> cases[] = {
		{ R"~(concat(_utf8mb4\'A\',_utf8mb4\'B\'))~", R"~(concat(_utf8mb4'A',_utf8mb4'B'))~" },
		{ R"~(_utf8mb4\'plain\')~", R"~(_utf8mb4'plain')~" },
		{ R"~(concat(_utf8mb4\'it\\\'s\',_utf8mb4\'x\'))~", R"~(concat(_utf8mb4'it\'s',_utf8mb4'x'))~" },
		{ R"~(concat(_utf8mb4\'a\\\\b\',_utf8mb4\'x\'))~", R"~(concat(_utf8mb4'a\\b',_utf8mb4'x'))~" },
		{ R"~(concat(_utf8mb4\'l1\\nl2\',_utf8mb4\'x\'))~", R"~(concat(_utf8mb4'l1\nl2',_utf8mb4'x'))~" },
		{ R"~(concat(_utf8mb4\'say "hi"\',_utf8mb4\'x\'))~", R"~(concat(_utf8mb4'say "hi"',_utf8mb4'x'))~" },
	};
	for (const auto& [reported, expected] : cases)
		CHECK(SqlLiteral::UnescapeServerExpression(reported) == expected);
}

TEST_CASE("Literal: an expression default that is not escaped is kept as it is")
{
	// Text the server did not escape (MariaDB, newer MySQL, expressions without quotes)
	for (const std::string reported : {
		"",
		"uuid()",
		"current_timestamp()",
		"(`a` + 5)",
		R"~(concat(_utf8mb4'A',_utf8mb4'B'))~",
		R"~(concat(_utf8mb4'it\'s',_utf8mb4'x'))~",
		R"~(concat('a\\b','x'))~",
	})
		CHECK(SqlLiteral::UnescapeServerExpression(reported) == reported);
}

TEST_CASE("Literal: BIT values are written as bit literals")
{
	CHECK(SqlLiteral::Bits(std::string("\x01", 1)) == "b'1'");
	CHECK(SqlLiteral::Bits(std::string("\x00", 1)) == "b'0'");
	CHECK(SqlLiteral::Bits(std::string("\x00\x05", 2)) == "b'101'");
	CHECK(SqlLiteral::Bits(std::string(8, '\xff')) == "b'" + std::string(64, '1') + "'");
}

TEST_CASE("Literal: binary is hex, and empty binary is an empty string")
{
	CHECK(SqlLiteral::Binary("\xDE\xAD\xBE\xEF") == "0xDEADBEEF");
	CHECK(SqlLiteral::Binary("") == "''");
}

TEST_CASE("Literal: an account is written as user and host")
{
	CHECK(SqlLiteral::Account("app", "%") == "'app'@'%'");
}

TEST_CASE("Identifier: names are quoted with backticks, and backticks inside are doubled")
{
	CHECK(SqlIdentifier::Quote("orders") == "`orders`");
	CHECK(SqlIdentifier::Quote("we`ird") == "`we``ird`");
	CHECK(SqlIdentifier::Qualified("db", "t") == "`db`.`t`");
	CHECK(SqlIdentifier::QuoteList({ "a", "b`c" }) == "`a`, `b``c`");
}

// ---- New in the C++ version ----

TEST_CASE("Literal: every special character is escaped")
{
	CHECK(SqlLiteral::Quote(std::string("\0\r\"\x1a", 4)) == "'\\0\\r\\\"\\Z'");
	CHECK(SqlLiteral::Quote("größe") == "'größe'");
}

TEST_CASE("Identifier: only plain names stay unquoted")
{
	CHECK(SqlIdentifier::QuoteIfNeeded("order_items2") == "order_items2");
	for (const char* name : { "", "order", "Select", "2fast", "my table", "größe", "a`b" }) {
		CAPTURE(name);
		CHECK(SqlIdentifier::QuoteIfNeeded(name) == SqlIdentifier::Quote(name));
	}
}
