// Edits of the results grid against a real MySQL or MariaDB server: from the statement of the user to the saved row.
#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

#include "core/db/DbSession.h"
#include "core/db/EditRunner.h"
#include "core/db/MetadataService.h"
#include "core/db/QueryExecutor.h"
#include "core/edit/EditableResult.h"
#include "core/edit/ResultEdits.h"
#include "tests/db/TestServer.h"

using namespace spyhop;

namespace {

// A table that is dropped at the end, and the result of a SELECT with its edits
struct EditFixture {
	TestServer server = TestServer::FromEnvironment();
	DbSession db{ server.profile, server.password };
	std::string table;

	EditFixture(const std::string& name, const std::string& definition, const std::string& rows)
		:
		table(name)
	{
		db.Query("CREATE TABLE " + table + " (" + definition + ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
		if (!rows.empty())
			db.Query("INSERT INTO " + table + " VALUES " + rows);
	}

	~EditFixture()
	{
		try {
			db.Query("ROLLBACK");
			db.Query("DROP TABLE " + table);
		} catch (const std::exception& error) {
			MESSAGE("could not clean up: " << std::string(error.what()));
		}
	}

	std::unique_ptr<ResultEdits>
	Select(const std::string& sql)
	{
		const StatementResult result = QueryExecutor::Execute(db, sql, 0);
		REQUIRE(result.errorMessage.value_or("") == "");
		REQUIRE(result.resultSets.size() == 1);
		auto edits = std::make_unique<ResultEdits>(result.resultSets[0]);
		MetadataService metadata(db);
		edits->SetPlan(EditableResult::Resolve(metadata, sql, edits->Columns(), db.CurrentSchema()));
		return edits;
	}

	std::string
	Value(const std::string& expression, const std::string& where = "1 = 1")
	{
		return db.Query("SELECT " + expression + " AS v FROM " + table + " WHERE " + where).Value(0, "v").value_or("NULL");
	}
};

} // namespace


TEST_CASE("Edit: every type of column takes a typed value")
{
	EditFixture fixture("spyhop_edit_types", "id BIGINT UNSIGNED PRIMARY KEY, i INT, d DECIMAL(30,10), f DOUBLE, b BIT(10), "
		"v VARCHAR(50), t TEXT, dt DATETIME(3), da DATE, ti TIME, y YEAR, e ENUM('a','b'), s SET('x','y'), j JSON, bin VARBINARY(20)",
		"(18446744073709551615, 1, 1, 1, b'1', 'v', 't', '2026-01-01', '2026-01-01', '01:00:00', 2026, 'a', 'x', '{}', 0x0102)");
	const auto edits = fixture.Select("SELECT * FROM spyhop_edit_types");
	REQUIRE(edits->Plan().readOnlyReason.value_or("") == "");
	const std::vector<std::string> typed = { "18446744073709551614", "-12", "12345678901234567890.0123456789", "1.5e-7", "513",
		"it's \\ \"quoted\" ÄÖ 😀", "two\nlines", "2027-02-03 04:05:06.789", "2027-02-03", "-12:34:56", "2030", "b", "x,y",
		"{\"a\": [1, 2]}" };
	for (size_t i = 0; i < typed.size(); i++)
		CHECK_FALSE(edits->SetText(0, static_cast<int>(i), typed[i]).has_value());
	const EditRunner::Outcome outcome = EditRunner::Run(fixture.db, edits->Statements(), false);
	REQUIRE(outcome.errorMessage.value_or("") == "");
	REQUIRE(outcome.results.size() == 1);
	CHECK(outcome.results[0].rowsAffected == 1);

	// The server has exactly what was typed
	const auto after = fixture.Select("SELECT * FROM spyhop_edit_types");
	for (const int i : { 0, 1, 2, 5, 6, 7, 8, 9, 10, 11, 12, 13 }) {
		CAPTURE(i);
		CHECK(CellInput::EditText(after->Cell(0, i), after->Columns()[i]) == typed[i]);
	}
	CHECK(fixture.Value("f = 1.5e-7") == "1");
	CHECK(fixture.Value("b + 0") == "513");
	CHECK(fixture.Value("HEX(bin)") == "0102");

	// The preview is SQL that does the same
	const auto back = fixture.Select("SELECT * FROM spyhop_edit_types");
	back->SetText(0, 1, "5");
	back->SetText(0, 4, "0b11");
	back->SetText(0, 5, "it's \\ back");
	back->SetNull(0, 6);
	const EditRunner::Outcome script
		= EditRunner::RunScript(fixture.db, { back->Statements()[0].previewSql }, false);
	REQUIRE(script.errorMessage.value_or("") == "");
	CHECK(fixture.Value("CONCAT_WS('|', i, b + 0, v, t IS NULL)") == "5|3|it's \\ back|1");
}


TEST_CASE("Edit: rows are added and deleted, and keys of several columns work")
{
	EditFixture fixture("spyhop_edit_rows", "a INT, b VARBINARY(4), n INT NOT NULL DEFAULT 42, g INT AS (a + 1), PRIMARY KEY (a, b)",
		"");
	fixture.db.Query("INSERT INTO spyhop_edit_rows (a, b) VALUES (1, 0xFF00), (1, 0xFF01), (2, 0xFF00)");
	const auto edits = fixture.Select("SELECT n AS number, g, b, a FROM spyhop_edit_rows ORDER BY a, b");
	REQUIRE(edits->Plan().readOnlyReason.value_or("") == "");
	CHECK_FALSE(edits->IsColumnEditable(1));
	CHECK_FALSE(edits->IsColumnEditable(2));
	edits->DeleteRows({ 1 });
	edits->SetText(2, 0, "7");
	CHECK(EditRunner::Run(fixture.db, edits->Statements(), false).errorMessage.value_or("") == "");
	CHECK(fixture.Value("GROUP_CONCAT(CONCAT(a, HEX(b), n) ORDER BY a, b)") == "1FF0042,2FF007");

	// A new row gets the defaults of the server
	EditFixture automatic("spyhop_edit_auto", "id INT AUTO_INCREMENT PRIMARY KEY, n INT NOT NULL DEFAULT 42", "");
	const auto added = automatic.Select("SELECT * FROM spyhop_edit_auto");
	added->AddRow();
	added->SetText(added->AddRow(), 1, "5");
	const EditRunner::Outcome outcome = EditRunner::Run(automatic.db, added->Statements(), false);
	CHECK(outcome.errorMessage.value_or("") == "");
	CHECK(automatic.Value("GROUP_CONCAT(CONCAT(id > 0, n) ORDER BY id)") == "142,15");
}


TEST_CASE("Edit: all or nothing")
{
	EditFixture fixture("spyhop_edit_atomic", "id INT PRIMARY KEY, n INT", "(1, 10), (2, 20), (3, 30)");
	const auto edits = fixture.Select("SELECT * FROM spyhop_edit_atomic");
	edits->SetText(0, 1, "11");
	edits->SetText(2, 1, "33");

	// Somebody else deletes the third row meanwhile
	fixture.db.Query("DELETE FROM spyhop_edit_atomic WHERE id = 3");
	EditRunner::Outcome outcome = EditRunner::Run(fixture.db, edits->Statements(), false);
	CHECK(outcome.errorMessage.value_or("").starts_with("Expected exactly 1 row to be affected, but it was 0."));
	CHECK(outcome.results.empty());
	CHECK(fixture.Value("SUM(n)") == "30");

	// A value that is already there still counts as one row
	const auto same = fixture.Select("SELECT * FROM spyhop_edit_atomic");
	same->SetText(0, 1, "12");
	fixture.db.Query("UPDATE spyhop_edit_atomic SET n = 12 WHERE id = 1");
	CHECK(EditRunner::Run(fixture.db, same->Statements(), false).errorMessage.value_or("") == "");

	// A script with an error
	outcome = EditRunner::RunScript(fixture.db, { "UPDATE spyhop_edit_atomic SET n = 0", "UPDATE no_such_table SET n = 0" }, false);
	CHECK(outcome.errorNumber == 1146);
	CHECK(fixture.Value("SUM(n)") == "32");
	CHECK(EditRunner::FindScriptProblem({ "UPDATE t SET a = 1", "COMMIT" }).has_value());
	CHECK(EditRunner::FindScriptProblem({ "DROP TABLE t" }).has_value());
	CHECK_FALSE(EditRunner::FindScriptProblem({ "UPDATE t SET a = 1" }).has_value());
}


TEST_CASE("Edit: inside the user's transaction an error undoes only the edits")
{
	EditFixture fixture("spyhop_edit_joined", "id INT PRIMARY KEY, n INT", "(1, 10), (2, 20)");
	fixture.db.Query("SET autocommit = 0");
	fixture.db.Query("UPDATE spyhop_edit_joined SET n = 100 WHERE id = 1");

	EditRunner::Outcome outcome = EditRunner::RunScript(fixture.db,
		{ "UPDATE spyhop_edit_joined SET n = 200 WHERE id = 2", "UPDATE no_such_table SET n = 0" }, true);
	CHECK_FALSE(outcome.Succeeded());
	CHECK_FALSE(outcome.isTransactionLost);
	CHECK(fixture.Value("SUM(n)") == "120");

	// Edits that work wait for the user's COMMIT
	const auto edits = fixture.Select("SELECT * FROM spyhop_edit_joined");
	edits->SetText(1, 1, "21");
	CHECK(EditRunner::Run(fixture.db, edits->Statements(), true).errorMessage.value_or("") == "");
	CHECK(fixture.Value("SUM(n)") == "121");
	fixture.db.Query("ROLLBACK");
	CHECK(fixture.Value("SUM(n)") == "30");
	fixture.db.Query("SET autocommit = 1");
}


TEST_CASE("Edit: a lost connection is told apart from other errors")
{
	EditFixture fixture("spyhop_edit_lost", "id INT PRIMARY KEY, n INT", "(1, 10)");
	DbSession other(fixture.server.profile, fixture.server.password);
	other.Query("SET autocommit = 0");
	const std::string id = other.Query("SELECT CONNECTION_ID() AS id").Text(0, "id");
	fixture.db.Query("KILL " + id);
	const EditRunner::Outcome outcome = EditRunner::RunScript(other, { "UPDATE spyhop_edit_lost SET n = 0" }, true);
	CHECK_FALSE(outcome.Succeeded());
	CHECK(outcome.isTransactionLost);
	CHECK(fixture.Value("n") == "10");
}
