#include "core/db/MetadataService.h"

#include "core/sql/SqlIdentifier.h"
#include "core/text/Ascii.h"

namespace spyhop {

MetadataService::MetadataService(QuerySource& source)
	:
	fSource(source)
{
}


std::string
MetadataService::GetServerVersion()
{
	const QueryTable table = fSource.Query("SELECT VERSION() AS VERSION_TEXT");
	return table.RowCount() == 1 ? table.Text(0, "VERSION_TEXT") : std::string();
}


std::vector<SchemaInfo>
MetadataService::GetSchemas()
{
	const QueryTable table = fSource.Query(
		"SELECT SCHEMA_NAME, DEFAULT_CHARACTER_SET_NAME, DEFAULT_COLLATION_NAME "
		"FROM information_schema.SCHEMATA "
		"ORDER BY SCHEMA_NAME");
	std::vector<SchemaInfo> schemas;
	for (int row = 0; row < table.RowCount(); row++) {
		schemas.push_back({ table.Text(row, "SCHEMA_NAME"), table.Value(row, "DEFAULT_CHARACTER_SET_NAME"),
			table.Value(row, "DEFAULT_COLLATION_NAME") });
	}
	return schemas;
}


std::vector<TableInfo>
MetadataService::GetTables(const std::string& schema)
{
	const QueryTable table = fSource.Query(
		"SELECT TABLE_NAME, TABLE_TYPE, ENGINE, TABLE_ROWS, TABLE_COMMENT "
		"FROM information_schema.TABLES "
		"WHERE TABLE_SCHEMA = ? "
		"ORDER BY TABLE_NAME",
		{ schema });
	std::vector<TableInfo> tables;
	for (int row = 0; row < table.RowCount(); row++) {
		// The type is "VIEW" or "SYSTEM VIEW" for a view
		tables.push_back({ table.Text(row, "TABLE_NAME"), Ascii::ContainsIgnoreCase(table.Text(row, "TABLE_TYPE"), "VIEW"),
			table.Value(row, "ENGINE"), table.Number(row, "TABLE_ROWS"), table.Value(row, "TABLE_COMMENT") });
	}
	return tables;
}


std::vector<RoutineInfo>
MetadataService::GetRoutines(const std::string& schema)
{
	const QueryTable table = fSource.Query(
		"SELECT ROUTINE_NAME, ROUTINE_TYPE "
		"FROM information_schema.ROUTINES "
		"WHERE ROUTINE_SCHEMA = ? "
		"ORDER BY ROUTINE_NAME",
		{ schema });
	std::vector<RoutineInfo> routines;
	for (int row = 0; row < table.RowCount(); row++) {
		routines.push_back({ table.Text(row, "ROUTINE_NAME"),
			Ascii::EqualsIgnoreCase(table.Text(row, "ROUTINE_TYPE"), "FUNCTION") });
	}
	return routines;
}


std::vector<TriggerInfo>
MetadataService::GetTriggers(const std::string& schema)
{
	const QueryTable table = fSource.Query(
		"SELECT TRIGGER_NAME, EVENT_OBJECT_TABLE, EVENT_MANIPULATION, ACTION_TIMING "
		"FROM information_schema.TRIGGERS "
		"WHERE TRIGGER_SCHEMA = ? "
		"ORDER BY TRIGGER_NAME",
		{ schema });
	std::vector<TriggerInfo> triggers;
	for (int row = 0; row < table.RowCount(); row++) {
		triggers.push_back({ table.Text(row, "TRIGGER_NAME"), table.Text(row, "EVENT_OBJECT_TABLE"),
			table.Text(row, "EVENT_MANIPULATION"), table.Text(row, "ACTION_TIMING") });
	}
	return triggers;
}


std::vector<EventInfo>
MetadataService::GetEvents(const std::string& schema)
{
	const QueryTable table = fSource.Query(
		"SELECT EVENT_NAME "
		"FROM information_schema.EVENTS "
		"WHERE EVENT_SCHEMA = ? "
		"ORDER BY EVENT_NAME",
		{ schema });
	std::vector<EventInfo> events;
	for (int row = 0; row < table.RowCount(); row++)
		events.push_back({ table.Text(row, "EVENT_NAME") });
	return events;
}


std::vector<ColumnSummary>
MetadataService::GetColumns(const std::string& schema, const std::string& table)
{
	const QueryTable result = fSource.Query(
		"SELECT COLUMN_NAME, COLUMN_TYPE, COLUMN_KEY, IS_NULLABLE "
		"FROM information_schema.COLUMNS "
		"WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ? "
		"ORDER BY ORDINAL_POSITION",
		{ schema, table });
	std::vector<ColumnSummary> columns;
	for (int row = 0; row < result.RowCount(); row++) {
		columns.push_back({ result.Text(row, "COLUMN_NAME"), result.Text(row, "COLUMN_TYPE"),
			result.Text(row, "COLUMN_KEY") == "PRI", Ascii::EqualsIgnoreCase(result.Text(row, "IS_NULLABLE"), "YES") });
	}
	return columns;
}


std::vector<std::string>
MetadataService::GetPrimaryKeyColumns(const std::string& schema, const std::string& table)
{
	const QueryTable result = fSource.Query(
		"SELECT COLUMN_NAME "
		"FROM information_schema.STATISTICS "
		"WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ? AND INDEX_NAME = 'PRIMARY' "
		"ORDER BY SEQ_IN_INDEX",
		{ schema, table });
	std::vector<std::string> columns;
	for (int row = 0; row < result.RowCount(); row++)
		columns.push_back(result.Text(row, "COLUMN_NAME"));
	return columns;
}


std::vector<std::string>
MetadataService::GetWritableColumns(const std::string& schema, const std::string& table)
{
	// All columns of the view are read, because old versions of MariaDB have no GENERATION_EXPRESSION
	const QueryTable result = fSource.Query(
		"SELECT * "
		"FROM information_schema.COLUMNS "
		"WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ? "
		"ORDER BY ORDINAL_POSITION",
		{ schema, table });
	std::vector<std::string> columns;
	for (int row = 0; row < result.RowCount(); row++) {
		// MySQL says DEFAULT_GENERATED for a column that only has an expression as its default
		const std::string extra = result.Text(row, "EXTRA");
		const bool isGenerated = !result.Text(row, "GENERATION_EXPRESSION").empty()
			|| Ascii::ContainsIgnoreCase(extra, "VIRTUAL") || Ascii::ContainsIgnoreCase(extra, "STORED GENERATED")
			|| Ascii::ContainsIgnoreCase(extra, "PERSISTENT");
		if (!isGenerated)
			columns.push_back(result.Text(row, "COLUMN_NAME"));
	}
	return columns;
}


std::vector<TableColumnName>
MetadataService::GetAllColumnNames(const std::string& schema)
{
	const QueryTable table = fSource.Query(
		"SELECT TABLE_NAME, COLUMN_NAME "
		"FROM information_schema.COLUMNS "
		"WHERE TABLE_SCHEMA = ? "
		"ORDER BY TABLE_NAME, ORDINAL_POSITION",
		{ schema });
	std::vector<TableColumnName> columns;
	for (int row = 0; row < table.RowCount(); row++)
		columns.push_back({ table.Text(row, "TABLE_NAME"), table.Text(row, "COLUMN_NAME") });
	return columns;
}


std::vector<ForeignKeyLink>
MetadataService::GetForeignKeyLinks(const std::string& schema)
{
	const QueryTable table = fSource.Query(
		"SELECT TABLE_NAME, CONSTRAINT_NAME, COLUMN_NAME, REFERENCED_TABLE_SCHEMA, REFERENCED_TABLE_NAME, "
		"REFERENCED_COLUMN_NAME "
		"FROM information_schema.KEY_COLUMN_USAGE "
		"WHERE TABLE_SCHEMA = ? AND REFERENCED_TABLE_NAME IS NOT NULL "
		"ORDER BY TABLE_NAME, CONSTRAINT_NAME, ORDINAL_POSITION",
		{ schema });

	// The columns of one key arrive next to each other
	std::vector<ForeignKeyLink> links;
	for (int row = 0; row < table.RowCount(); row++) {
		const std::string tableName = table.Text(row, "TABLE_NAME");
		const std::string constraintName = table.Text(row, "CONSTRAINT_NAME");
		if (links.empty() || links.back().table != tableName || links.back().constraintName != constraintName) {
			links.push_back({ tableName, constraintName, {}, table.Text(row, "REFERENCED_TABLE_SCHEMA"),
				table.Text(row, "REFERENCED_TABLE_NAME"), {} });
		}
		links.back().columns.push_back(table.Text(row, "COLUMN_NAME"));
		links.back().referencedColumns.push_back(table.Text(row, "REFERENCED_COLUMN_NAME"));
	}
	return links;
}


std::optional<std::string>
MetadataService::GetCreateStatement(ObjectKind kind, const std::string& schema, const std::string& name)
{
	// Every kind has the text in a column of another name. Names cannot be sent as parameters here.
	struct Command {
		const char* keyword;
		const char* column;
	};
	static constexpr Command kCommands[] = {
		{ "TABLE", "Create Table" }, { "VIEW", "Create View" }, { "PROCEDURE", "Create Procedure" },
		{ "FUNCTION", "Create Function" }, { "TRIGGER", "SQL Original Statement" }, { "EVENT", "Create Event" }
	};
	const Command& command = kCommands[static_cast<int>(kind)];
	const QueryTable table
		= fSource.Query(std::string("SHOW CREATE ") + command.keyword + " " + SqlIdentifier::Qualified(schema, name));
	if (table.RowCount() == 0)
		return std::nullopt;

	// SHOW CREATE TABLE also works for a view, and then answers like SHOW CREATE VIEW
	const std::optional<std::string> text = table.Value(0, command.column);
	return text || kind != ObjectKind::Table ? text : table.Value(0, "Create View");
}


std::optional<int64_t>
MetadataService::GetTableRowEstimate(const std::string& schema, const std::string& table)
{
	const QueryTable result = fSource.Query(
		"SELECT TABLE_ROWS "
		"FROM information_schema.TABLES "
		"WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ?",
		{ schema, table });
	return result.RowCount() == 1 ? result.Number(0, "TABLE_ROWS") : std::nullopt;
}


std::optional<TableTuningInfo>
MetadataService::GetTuningInfo(const std::string& schema, const std::string& table)
{
	// The names come back as the server stores them
	const QueryTable tables = fSource.Query(
		"SELECT TABLE_SCHEMA, TABLE_NAME, TABLE_TYPE, TABLE_ROWS, ROW_FORMAT "
		"FROM information_schema.TABLES "
		"WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ?",
		{ schema, table });
	if (tables.RowCount() == 0)
		return std::nullopt;
	TableTuningInfo info;
	info.schema = tables.Text(0, "TABLE_SCHEMA");
	info.table = tables.Text(0, "TABLE_NAME");
	info.isView = Ascii::ContainsIgnoreCase(tables.Text(0, "TABLE_TYPE"), "VIEW");
	info.rowEstimate = tables.Number(0, "TABLE_ROWS");
	info.rowFormat = tables.Value(0, "ROW_FORMAT");
	info.columns = GetColumns(schema, table);

	// One row for each column of each index. MySQL gives no column name for an expression.
	const QueryTable parts = fSource.Query(
		"SELECT INDEX_NAME, NON_UNIQUE, COLUMN_NAME, SUB_PART, INDEX_TYPE "
		"FROM information_schema.STATISTICS "
		"WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ? "
		"ORDER BY INDEX_NAME = 'PRIMARY' DESC, INDEX_NAME, SEQ_IN_INDEX",
		{ schema, table });
	for (int row = 0; row < parts.RowCount(); row++) {
		const std::string name = parts.Text(row, "INDEX_NAME");
		if (info.indexes.empty() || info.indexes.back().name != name) {
			info.indexes.push_back({ name, parts.Number(row, "NON_UNIQUE") == 0,
				Ascii::ToUpper(parts.Text(row, "INDEX_TYPE")), {} });
		}
		info.indexes.back().parts.push_back({ parts.Text(row, "COLUMN_NAME"), parts.Number(row, "SUB_PART") });
	}
	return info;
}

} // namespace spyhop
