// Tests of the way from an edited cell to a statement
#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

#include "core/edit/EditStatement.h"
#include "core/edit/EditableResult.h"
#include "core/edit/ResultEdits.h"
#include "core/grid/GridPaste.h"

using namespace spyhop;
using Kind = SqlParameter::Kind;
using RowState = ResultEdits::RowState;

namespace {

// ---- Mapping ----


// "id,name,-" with "-" for a read-only column and the key places behind it, or the reason
std::string
Map(const std::string& sql, const std::vector<std::string>& labels, const std::vector<std::string>& keys = { "id" },
	const std::vector<std::string>& writable = { "id", "name", "email" })
{
	std::vector<ResultColumn> columns;
	for (const std::string& label : labels)
		columns.push_back({ label, "VARCHAR", ValueKind::Text });
	const EditableResult result = EditableResult::Map(SelectAnalyzer::Analyze(sql), "shop", columns, keys, writable);
	if (!result.IsEditable())
		return *result.readOnlyReason;
	std::string text;
	for (const std::optional<std::string>& target : result.targetColumns)
		text += target.value_or("-") + ",";
	text += " key";
	for (const int index : result.keyIndexes)
		text += " " + std::to_string(index);
	return text;
}


// ---- A small table: id (key), name, price, note, flag ----


const std::vector<ResultColumn> kColumns = { { "id", "INT", ValueKind::Number }, { "name", "VARCHAR", ValueKind::Text },
	{ "price", "DECIMAL", ValueKind::Number }, { "note", "TEXT", ValueKind::Text }, { "flag", "BIT", ValueKind::Bit } };


EditableResult
Plan()
{
	EditableResult plan;
	plan.schema = "shop";
	plan.table = "products";
	plan.keyIndexes = { 0 };
	plan.targetColumns = { "id", "name", "price", "note", "flag" };
	return plan;
}


// Two rows: 7 Pen 1.50 NULL 0, and 8 Ink 3.00 blue 1
struct Fixture {
	std::shared_ptr<ResultSet> result = std::make_shared<ResultSet>(kColumns);
	ResultEdits edits{ result };

	Fixture()
	{
		result->AddRow({ "7", "Pen", "1.50", std::nullopt, std::string_view("\0", 1) });
		result->AddRow({ "8", "Ink", "3.00", "blue", "\1" });
		edits.SetPlan(Plan());
	}

	std::string Script() const { return EditStatements::PreviewScript(edits.Statements()); }
};

} // namespace


TEST_CASE("Editable result: columns are matched to the table")
{
	CHECK(Map("SELECT id, name FROM c", { "id", "name" }) == "id,name, key 0");
	CHECK(Map("SELECT name AS customer, id AS ident FROM c", { "customer", "ident" }) == "name,id, key 1");
	CHECK(Map("SELECT * FROM c", { "id", "name", "email" }) == "id,name,email, key 0");
	CHECK(Map("SELECT *, UPPER(name) AS shout FROM c", { "id", "name", "email", "shout" }) == "id,name,email,-, key 0");
	CHECK(Map("SELECT 1 AS total, *, 2 AS x FROM c", { "total", "id", "name", "email", "x" }) == "-,id,name,email,-, key 1");
	CHECK(Map("SELECT ID, NAME FROM c", { "ID", "NAME" }) == "id,name, key 0");
	CHECK(Map("SELECT id, id AS again, name FROM c", { "id", "again", "name" }) == "id,-,name, key 0");
	CHECK(Map("SELECT id, bogus FROM c", { "id", "bogus" }) == "id,-, key 0");
	CHECK(Map("SELECT region, name, order_no FROM o", { "region", "name", "order_no" }, { "order_no", "region" },
		{ "order_no", "region", "name" }) == "region,name,order_no, key 2 0");
}


TEST_CASE("Editable result: reasons for read-only")
{
	CHECK(Map("SELECT name FROM c", { "name" }) == "the result does not include the primary key (id)");
	CHECK(Map("SELECT id + 0 AS id, name FROM c", { "id", "name" }) == "the result does not include the primary key (id)");
	CHECK(Map("SELECT a, x FROM t", { "a", "x" }, { "a", "b" }, { "a", "b", "x" })
		== "the result does not include the primary key (b)");
	CHECK(Map("SELECT id, name FROM c", { "id", "name" }, { "id" }, { "name" })
		== "the result does not include the primary key (id)");
	CHECK(Map("SELECT * FROM audit_log", { "at" }, {}) == "`audit_log` has no primary key (or is a view)");
	CHECK(Map("SELECT * FROM a JOIN b ON a.id = b.id", { "id", "id" }) == "the query joins several tables");
	CHECK(Map("SELECT *, * FROM c", { "id", "id" }) == "the SELECT list uses * more than once");
	CHECK(Map("SELECT id, name, email FROM c", { "id", "name" })
		== "the result columns could not be matched to the SELECT list");
}


TEST_CASE("Edits: an UPDATE has only what changed, and finds the row by the key it was read with")
{
	Fixture fixture;
	CHECK_FALSE(fixture.edits.SetText(0, 1, "O'Brien").has_value());
	CHECK_FALSE(fixture.edits.SetText(0, 0, "70").has_value());
	const std::vector<EditStatement> statements = fixture.edits.Statements();
	REQUIRE(statements.size() == 1);
	CHECK(statements[0].sql == "UPDATE `shop`.`products` SET `id` = ?, `name` = ? WHERE `id` = ? LIMIT 1");
	CHECK(statements[0].previewSql
		== "UPDATE `shop`.`products` SET `id` = 70, `name` = 'O\\'Brien' WHERE `id` = 7 LIMIT 1");
	CHECK(statements[0].expectsSingleRow);
	CHECK((statements[0].parameters == std::vector<SqlParameter>{ { Kind::Integer, "70" }, { Kind::Text, "O'Brien" },
		{ Kind::Integer, "7" } }));

	// Typed back to what it was
	fixture.edits.SetText(0, 1, "Pen");
	fixture.edits.SetText(0, 0, "7");
	CHECK(fixture.edits.PendingCount() == 0);
	CHECK((fixture.edits.StateOf(0) == RowState::Unchanged));
}


TEST_CASE("Edits: NULL and cleared cells")
{
	Fixture fixture;
	fixture.edits.SetText(1, 1, "");
	fixture.edits.SetText(1, 2, "");
	fixture.edits.SetNull(1, 3);
	CHECK(fixture.Script() == "UPDATE `shop`.`products` SET `name` = '', `price` = NULL, `note` = NULL WHERE `id` = 8 LIMIT 1;\n");
	CHECK_FALSE(fixture.edits.Cell(1, 2).has_value());
	CHECK(fixture.edits.IsCellChanged(1, 2));
	CHECK_FALSE(fixture.edits.IsCellChanged(1, 0));

	CHECK_FALSE(CellInput::Parse("", { "j", "JSON", ValueKind::Text }).value.has_value());
	CHECK_FALSE(CellInput::Parse("", { "d", "DATE", ValueKind::DateTime }).value.has_value());
}


TEST_CASE("Edits: BIT columns take numbers and words")
{
	Fixture fixture;
	const auto typed = [&](const std::string& text) {
		CHECK_FALSE(fixture.edits.SetText(0, 4, text).has_value());
		const std::vector<EditStatement> statements = fixture.edits.Statements();
		return statements.empty() ? "" : statements[0].parameters[0].value.value_or("NULL") + " " + statements[0].previewSql;
	};
	const std::string start = "UPDATE `shop`.`products` SET `flag` = ";
	const std::string end = " WHERE `id` = 7 LIMIT 1";
	for (const char* one : { "1", "true", "b'1'", " 1 " })
		CHECK(typed(one) == "1 " + start + "b'1'" + end);
	CHECK(typed("0b101") == "5 " + start + "b'101'" + end);
	CHECK(typed("258") == "258 " + start + "b'100000010'" + end);
	CHECK(typed("FALSE") == "");

	// Text without a meaning is refused, and the cell keeps its value
	CHECK(fixture.edits.SetText(0, 4, "maybe").has_value());
	CHECK(fixture.edits.PendingCount() == 0);
}


TEST_CASE("Edits: new and deleted rows")
{
	Fixture fixture;
	const int row = fixture.edits.AddRow();
	CHECK(row == 2);
	CHECK(fixture.edits.RowCount() == 3);
	fixture.edits.SetText(row, 1, "Eraser");
	fixture.edits.SetText(row, 2, "0.75");
	fixture.edits.SetText(1, 1, "Black ink");
	fixture.edits.DeleteRows({ 1 });
	CHECK(fixture.edits.PendingCount() == 2);
	CHECK((fixture.edits.StateOf(1) == RowState::Deleted));
	CHECK((fixture.edits.StateOf(2) == RowState::Added));
	CHECK_FALSE(fixture.edits.IsCellEditable(1, 1));

	// Deleting comes first, so its key can be used again
	CHECK(fixture.Script() == "DELETE FROM `shop`.`products` WHERE `id` = 8 LIMIT 1;\n"
		"INSERT INTO `shop`.`products` (`name`, `price`) VALUES ('Eraser', 0.75);\n");
	CHECK((fixture.edits.Statements()[1].parameters
		== std::vector<SqlParameter>{ { Kind::Text, "Eraser" }, { Kind::Decimal, "0.75" } }));
	CHECK_FALSE(fixture.edits.Statements()[1].expectsSingleRow);

	// A new row that is deleted leaves nothing behind
	fixture.edits.AddRow();
	fixture.edits.DeleteRows({ 2, 3 });
	CHECK(fixture.edits.RowCount() == 2);
	fixture.edits.Revert();
	CHECK(fixture.edits.PendingCount() == 0);
	CHECK(fixture.edits.Cell(1, 1) == CellValue("Ink"));
}


TEST_CASE("Edits: applied edits stay on screen and cannot be applied twice")
{
	Fixture fixture;
	fixture.edits.SetText(0, 1, "Pencil");
	fixture.edits.Accept("the changes were saved");
	CHECK(fixture.edits.Cell(0, 1) == CellValue("Pencil"));
	CHECK(fixture.edits.PendingCount() == 0);
	CHECK(fixture.edits.Statements().empty());
	CHECK_FALSE(fixture.edits.IsCellEditable(0, 1));
}


TEST_CASE("Edits: columns that cannot be written are left alone")
{
	// SELECT id AS ident, UPPER(name) AS shout, data FROM products
	const std::vector<ResultColumn> columns = { { "ident", "INT", ValueKind::Number }, { "shout", "VARCHAR", ValueKind::Text },
		{ "data", "BLOB", ValueKind::Binary } };
	const auto result = std::make_shared<ResultSet>(columns);
	result->AddRow({ "7", "PEN", "\1\2" });
	ResultEdits edits(result);
	CHECK_FALSE(edits.IsColumnEditable(0));

	EditableResult plan;
	plan.schema = "shop";
	plan.table = "products";
	plan.keyIndexes = { 0 };
	plan.targetColumns = { "id", std::nullopt, "data" };
	edits.SetPlan(plan);
	edits.SetText(0, 1, "typed over it");
	edits.SetText(0, 2, "typed over it");
	CHECK(edits.PendingCount() == 0);
	edits.DeleteRows({ 0 });
	CHECK(edits.Statements()[0].sql == "DELETE FROM `shop`.`products` WHERE `id` = ? LIMIT 1");

	// Without a key nothing is written at all
	plan.keyIndexes = {};
	CHECK_THROWS(EditStatements::Delete(plan, columns, { "7", "PEN", std::nullopt }));
	plan.keyIndexes = { 1 };
	CHECK_THROWS(EditStatements::Delete(plan, columns, { "7", "PEN", std::nullopt }));
}


TEST_CASE("Edits: keys of other types")
{
	EditableResult plan;
	plan.schema = "s";
	plan.table = "t";
	plan.keyIndexes = { 0, 1, 2 };
	plan.targetColumns = { "a", "b", "c" };
	const std::vector<ResultColumn> columns = { { "a", "BINARY", ValueKind::Binary }, { "b", "BIGINT UNSIGNED", ValueKind::Number },
		{ "c", "DATETIME", ValueKind::DateTime } };
	const EditStatement statement
		= EditStatements::Delete(plan, columns, { "\x0a\xff", "18446744073709551615", "2026-01-02 03:04:05" });
	CHECK(statement.previewSql == "DELETE FROM `s`.`t` WHERE `a` = 0x0AFF AND `b` = 18446744073709551615 "
		"AND `c` = '2026-01-02 03:04:05' LIMIT 1");
	CHECK((statement.parameters == std::vector<SqlParameter>{ { Kind::Binary, "\x0a\xff" },
		{ Kind::Integer, "18446744073709551615" }, { Kind::Text, "2026-01-02 03:04:05" } }));
}


TEST_CASE("Edits: a reviewed script counts as changed only when its text changed")
{
	CHECK(EditStatements::IsSameScript("DELETE 1;\nDELETE 2;\n", "DELETE 1;\r\nDELETE 2;"));
	CHECK_FALSE(EditStatements::IsSameScript("DELETE 1;\n", "DELETE 2;\n"));
}


TEST_CASE("Paste: text is cut into rows and cells")
{
	using Rows = std::vector<std::vector<std::string>>;
	CHECK(GridPaste::Split("").empty());
	CHECK((GridPaste::Split("hello") == Rows{ { "hello" } }));
	CHECK((GridPaste::Split("a\tb\r\nc\td\ne\tf\rg\th") == Rows{ { "a", "b" }, { "c", "d" }, { "e", "f" }, { "g", "h" } }));
	CHECK((GridPaste::Split("a\t\r\n") == Rows{ { "a", "" } }));
	CHECK((GridPaste::Split("a\n\n") == Rows{ { "a" }, { "" } }));
}


TEST_CASE("Paste: the current time as text")
{
	const std::string now = "2026-01-02T03:04:05Z";
	CHECK(GridPaste::CurrentTimeLabel("DATETIME") == "Enter current UTC date and time");
	CHECK_FALSE(GridPaste::CurrentTimeLabel("TIMESTAMP").has_value());
	CHECK(GridPaste::CurrentTimeText("DATETIME", now) == "2026-01-02 03:04:05");
	CHECK(GridPaste::CurrentTimeText("DATE", now) == "2026-01-02");
	CHECK(GridPaste::CurrentTimeText("TIME", now) == "03:04:05");
}
