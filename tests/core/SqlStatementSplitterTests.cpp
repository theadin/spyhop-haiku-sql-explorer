// Ported from SqlStatementSplitterTests.cs in the C# app.
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/sql/SqlStatementSplitter.h"
#include "core/text/Ascii.h"

using namespace spyhop;
using Strings = std::vector<std::string>;

namespace {

// Splits a script and returns only the statement texts
Strings
Texts(std::string_view script)
{
	Strings texts;
	for (const SqlStatement& statement : SqlStatementSplitter::Split(script))
		texts.push_back(statement.text);
	return texts;
}


// Feeds a script to ScanChunk in small pieces, as a file importer does, and returns every statement
Strings
ScanInPieces(const std::string& script, size_t pieceSize)
{
	Strings texts;
	std::string pending;
	std::string delimiter(SqlStatementSplitter::kDefaultDelimiter);

	const auto scanPending = [&] {
		const SqlScanResult scan = SqlStatementSplitter::ScanChunk(pending, delimiter);
		for (const SqlStatement& statement : scan.statements)
			texts.push_back(statement.text);
		pending.erase(0, scan.consumedLength);
		delimiter = scan.delimiterAtConsumed;
	};

	for (size_t offset = 0; offset < script.size(); offset += pieceSize) {
		pending += script.substr(offset, pieceSize);
		scanPending();
	}

	// The end of the file: whatever is left is the last statement
	pending += delimiter;
	scanPending();
	return texts;
}

} // namespace


TEST_CASE("Splitter: splits on semicolons")
{
	CHECK(Texts("SELECT 1; SELECT 2;") == Strings{ "SELECT 1", "SELECT 2" });
}

TEST_CASE("Splitter: keeps the final statement without a semicolon")
{
	CHECK(Texts("SELECT 1;\nSELECT 2") == Strings{ "SELECT 1", "SELECT 2" });
}

TEST_CASE("Splitter: ignores semicolons inside strings and backticks")
{
	CHECK(Texts("INSERT INTO t VALUES ('a;b', \"c;d\", 'it''s; ok'); SELECT `we;ird` FROM t;").size() == 2);
}

TEST_CASE("Splitter: handles a backslash-escaped quote")
{
	CHECK(Texts("SELECT 'it\\'s; fine';").size() == 1);
}

TEST_CASE("Splitter: ignores semicolons inside comments")
{
	CHECK(Texts("SELECT 1; -- comment; still comment\nSELECT 2; # another; one\nSELECT 3; /* block; comment */ SELECT 4;")
		== Strings{ "SELECT 1", "SELECT 2", "SELECT 3", "SELECT 4" });
}

TEST_CASE("Splitter: a double dash without a space is not a comment")
{
	// "5--3" is arithmetic (5 - (-3)), so the semicolon after it must still split
	CHECK(Texts("SELECT 5--3; SELECT 1;") == Strings{ "SELECT 5--3", "SELECT 1" });
}

TEST_CASE("Splitter: skips statements that are only comments or empty")
{
	CHECK(Texts("-- nothing here\n;; /* nope */ ; SELECT 1;") == Strings{ "SELECT 1" });
}

TEST_CASE("Splitter: supports the DELIMITER command for stored routines")
{
	const Strings statements = Texts(
		"DELIMITER $$\nCREATE PROCEDURE p()\nBEGIN\n    SELECT 1;\n    SELECT 2;\nEND$$\nDELIMITER ;\nSELECT 3;");

	REQUIRE(statements.size() == 2);
	CHECK(statements[0].starts_with("CREATE PROCEDURE p()"));
	CHECK(statements[0].ends_with("END"));
	CHECK(statements[1] == "SELECT 3");
}

TEST_CASE("Splitter: executable comments count as statements")
{
	CHECK(Texts("/*!40101 SET NAMES utf8 */;").size() == 1);
	CHECK(Texts("/*M!100616 SET NOTE_VERBOSITY=0 */;").size() == 1);
	CHECK(Texts("/* M! */;").empty());
}

TEST_CASE("Splitter: scanning in chunks gives the same statements as splitting the whole script")
{
	const std::string script = R"(-- header comment; with semicolon
SET NAMES utf8mb4;
/* block ; comment */
INSERT INTO t VALUES ('a;b', "c;d", 'it''s'), (2, 'x\'y;z');
DELIMITER $$
CREATE PROCEDURE p()
BEGIN
    SELECT 1;
    SELECT 2;
END$$
DELIMITER ;
# trailing comment
SELECT 5--3;)";

	// SET NAMES, INSERT, CREATE PROCEDURE, SELECT 5--3
	const Strings expected = Texts(script);
	CHECK(expected.size() == 4);

	for (const size_t pieceSize : {
		1,
		2,
		3,
		7,
		64,
	}) {
		CAPTURE(pieceSize);
		CHECK(ScanInPieces(script, pieceSize) == expected);
	}
}

TEST_CASE("Splitter: ScanChunk keeps an unfinished statement for the next chunk")
{
	const std::string_view text = "SELECT 1; SELECT 'half";
	const SqlScanResult scan = SqlStatementSplitter::ScanChunk(text, SqlStatementSplitter::kDefaultDelimiter);

	REQUIRE(scan.statements.size() == 1);
	CHECK(scan.statements[0].text == "SELECT 1");
	CHECK(Ascii::Trim(text.substr(scan.consumedLength)) == "SELECT 'half");
}

TEST_CASE("Splitter: FindAtOffset picks the statement containing the caret")
{
	const auto statements = SqlStatementSplitter::Split("SELECT 1;\nSELECT 2;\nSELECT 3;");

	CHECK(SqlStatementSplitter::FindAtOffset(statements, 3)->text == "SELECT 1");
	CHECK(SqlStatementSplitter::FindAtOffset(statements, 15)->text == "SELECT 2");
	CHECK(SqlStatementSplitter::FindAtOffset(statements, 1000)->text == "SELECT 3");
	CHECK_FALSE(SqlStatementSplitter::FindAtOffset({}, 0).has_value());
}

TEST_CASE("Splitter: reports the offsets of the statement text")
{
	const std::string script = "  SELECT 1  ;";
	const auto statements = SqlStatementSplitter::Split(script);

	REQUIRE(statements.size() == 1);
	CHECK(statements[0].start == 2);
	CHECK(statements[0].end == 10);
	CHECK(statements[0].fullEnd == script.size());
}

// ---- New in the C++ version ----

TEST_CASE("Splitter: offsets are byte offsets when the script has characters outside ASCII")
{
	const std::string script = "SELECT 'größe;'; SELECT '日本';";
	const auto statements = SqlStatementSplitter::Split(script);

	REQUIRE(statements.size() == 2);
	CHECK(statements[0].text == "SELECT 'größe;'");
	CHECK(statements[1].text == "SELECT '日本'");
	CHECK(script.substr(statements[1].start, statements[1].end - statements[1].start) == statements[1].text);
}

TEST_CASE("Splitter: unfinished quotes and comments do not run past the end")
{
	CHECK(Texts("SELECT 'abc\\") == Strings{ "SELECT 'abc\\" });
	CHECK(Texts("SELECT `abc") == Strings{ "SELECT `abc" });
	CHECK(Texts("SELECT 1 /* abc") == Strings{ "SELECT 1 /* abc" });
	CHECK(Texts("").empty());
}
