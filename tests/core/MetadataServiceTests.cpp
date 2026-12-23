// Tests of how the server's answers are read. The queries themselves run against real servers in tests/db.
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "core/db/MetadataService.h"

using namespace spyhop;

namespace {

// Gives the same answer to every query and remembers the last one
class FakeSource : public QuerySource {
public:
	QueryTable answer;
	std::string sql;
	std::vector<std::string> parameters;

	QueryTable
	Query(const std::string& text, const std::vector<std::string>& values) override
	{
		sql = text;
		parameters = values;
		return answer;
	}
};

} // namespace


TEST_CASE("Query table: values are found by name")
{
	QueryTable table({ "Name", "COUNT" });
	table.AddRow({ "a", "12" });
	table.AddRow({ std::nullopt, "x" });
	CHECK(table.RowCount() == 2);
	CHECK(table.Value(0, "NAME") == "a");
	CHECK(table.Number(0, "count") == 12);
	CHECK_FALSE(table.Value(1, "name").has_value());
	CHECK(table.Text(1, "name") == "");
	CHECK_FALSE(table.Number(1, "count").has_value());

	// A column the server does not have
	CHECK_FALSE(table.Value(0, "missing").has_value());
}

TEST_CASE("Metadata: tables and views, in any column order and with missing columns")
{
	FakeSource source;
	source.answer = QueryTable({ "TABLE_TYPE", "TABLE_NAME", "TABLE_ROWS", "ENGINE" });
	source.answer.AddRow({ "BASE TABLE", "orders", "12", "InnoDB" });
	source.answer.AddRow({ "VIEW", "open_orders", std::nullopt, std::nullopt });
	source.answer.AddRow({ "SYSTEM VIEW", "COLUMNS", "0", "MEMORY" });
	const std::vector<TableInfo> tables = MetadataService(source).GetTables("sh'op");
	REQUIRE(tables.size() == 3);
	CHECK(tables[0].name == "orders");
	CHECK_FALSE(tables[0].isView);
	CHECK(tables[0].rowEstimate == 12);
	CHECK(tables[0].engine == "InnoDB");
	CHECK_FALSE(tables[0].comment.has_value());
	CHECK(tables[1].isView);
	CHECK_FALSE(tables[1].rowEstimate.has_value());
	CHECK(tables[2].isView);

	// Names travel as parameters and are never part of the SQL text
	CHECK(source.parameters == std::vector<std::string>{ "sh'op" });
	CHECK(source.sql.find("sh'op") == std::string::npos);
}

TEST_CASE("Metadata: a foreign key of several columns is one link")
{
	FakeSource source;
	source.answer = QueryTable({ "TABLE_NAME", "CONSTRAINT_NAME", "COLUMN_NAME", "REFERENCED_TABLE_SCHEMA",
		"REFERENCED_TABLE_NAME", "REFERENCED_COLUMN_NAME" });
	source.answer.AddRow({ "items", "fk", "order_id", "shop", "orders", "id" });
	source.answer.AddRow({ "items", "fk", "order_year", "shop", "orders", "year" });
	source.answer.AddRow({ "notes", "fk", "item_id", "shop", "items", "id" });
	const std::vector<ForeignKeyLink> links = MetadataService(source).GetForeignKeyLinks("shop");
	REQUIRE(links.size() == 2);
	CHECK(links[0].table == "items");
	CHECK(links[0].columns == std::vector<std::string>{ "order_id", "order_year" });
	CHECK(links[0].referencedColumns == std::vector<std::string>{ "id", "year" });
	CHECK(links[1].table == "notes");
	CHECK(links[1].referencedTable == "items");
}

TEST_CASE("Metadata: columns, and a row count that is not known")
{
	FakeSource source;
	source.answer = QueryTable({ "COLUMN_NAME", "COLUMN_TYPE", "COLUMN_KEY", "IS_NULLABLE" });
	source.answer.AddRow({ "id", "int", "PRI", "NO" });
	source.answer.AddRow({ "name", "varchar(50)", "MUL", "YES" });
	const std::vector<ColumnSummary> columns = MetadataService(source).GetColumns("shop", "orders");
	REQUIRE(columns.size() == 2);
	CHECK(columns[0].isPrimaryKey);
	CHECK_FALSE(columns[0].isNullable);
	CHECK(columns[1].dataType == "varchar(50)");
	CHECK_FALSE(columns[1].isPrimaryKey);
	CHECK(columns[1].isNullable);

	source.answer = QueryTable({ "TABLE_ROWS" });
	CHECK_FALSE(MetadataService(source).GetTableRowEstimate("shop", "missing").has_value());
}


TEST_CASE("Metadata: the CREATE statement of an object")
{
	using Kind = MetadataService::ObjectKind;
	FakeSource source;
	source.answer = QueryTable({ "Table", "Create Table" });
	source.answer.AddRow({ "orders", "CREATE TABLE `orders` ()" });
	CHECK(MetadataService(source).GetCreateStatement(Kind::Table, "a`b", "orders") == "CREATE TABLE `orders` ()");
	CHECK(source.sql == "SHOW CREATE TABLE `a``b`.`orders`");

	// The definition is NULL when the user may not read the routine
	source.answer = QueryTable({ "Procedure", "sql_mode", "Create Procedure" });
	source.answer.AddRow({ "p", "", std::nullopt });
	CHECK_FALSE(MetadataService(source).GetCreateStatement(Kind::Procedure, "shop", "p"));
	CHECK(source.sql == "SHOW CREATE PROCEDURE `shop`.`p`");

	source.answer = QueryTable({ "Trigger", "SQL Original Statement" });
	CHECK_FALSE(MetadataService(source).GetCreateStatement(Kind::Trigger, "shop", "t"));
}


TEST_CASE("Metadata: the primary key columns")
{
	FakeSource source;
	source.answer = QueryTable({ "COLUMN_NAME" });
	source.answer.AddRow({ "tenant" });
	source.answer.AddRow({ "id" });
	CHECK(MetadataService(source).GetPrimaryKeyColumns("shop", "orders") == std::vector<std::string>{ "tenant", "id" });
	CHECK(source.parameters == std::vector<std::string>{ "shop", "orders" });
}


TEST_CASE("Metadata: generated columns cannot be written, on both servers and on old ones")
{
	FakeSource source;
	source.answer = QueryTable({ "COLUMN_NAME", "EXTRA", "GENERATION_EXPRESSION" });
	source.answer.AddRow({ "id", "auto_increment", "" });
	source.answer.AddRow({ "created", "DEFAULT_GENERATED on update CURRENT_TIMESTAMP", "" });
	source.answer.AddRow({ "full_name", "VIRTUAL GENERATED", "concat(`a`,`b`)" });
	source.answer.AddRow({ "total", "STORED GENERATED", "`a` + `b`" });
	source.answer.AddRow({ "plain", "", std::nullopt });
	CHECK(MetadataService(source).GetWritableColumns("s", "t") == std::vector<std::string>{ "id", "created", "plain" });

	// MariaDB 10.1 and older
	source.answer = QueryTable({ "COLUMN_NAME", "EXTRA" });
	source.answer.AddRow({ "id", "" });
	source.answer.AddRow({ "a", "VIRTUAL" });
	source.answer.AddRow({ "b", "PERSISTENT" });
	CHECK(MetadataService(source).GetWritableColumns("s", "t") == std::vector<std::string>{ "id" });
}
