#include "core/designer/TableReader.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

#include "core/db/DbError.h"
#include "core/designer/TriggerStatement.h"
#include "core/sql/SqlLiteral.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// The first word of a type: "int" of "int(11) unsigned"
std::string
BaseType(const std::string& type)
{
	return Ascii::ToLower(type.substr(0, type.find_first_of("( ")));
}


bool
IsNumericType(const std::string& baseType)
{
	static const std::set<std::string> kTypes = { "tinyint", "smallint", "mediumint", "int", "integer", "bigint", "decimal",
		"numeric", "float", "double", "real", "bit", "year", "bool", "boolean" };
	return kTypes.contains(baseType);
}


// CURRENT_TIMESTAMP, CURRENT_TIMESTAMP(3) and now()
bool
IsCurrentTime(const std::string& text)
{
	return Ascii::StartsWithIgnoreCase(text, "CURRENT_TIMESTAMP") || Ascii::StartsWithIgnoreCase(text, "now(");
}


// information_schema shows a default as bare text on MySQL. This gives the SQL for it.
std::string
DefaultClause(const std::string& text, const std::string& type, const std::string& extra, bool isMariaDb)
{
	// MariaDB shows SQL already
	if (isMariaDb)
		return Ascii::EqualsIgnoreCase(text, "NULL") ? "" : text;

	// An expression has to be in parentheses
	const std::string baseType = BaseType(type);
	if (extra.find("default_generated") != std::string::npos) {
		const std::string expression = SqlLiteral::UnescapeServerExpression(text);
		return IsCurrentTime(expression) ? expression : "(" + expression + ")";
	}

	// MySQL 5.7 does not mark the current time
	if ((baseType == "timestamp" || baseType == "datetime") && IsCurrentTime(text))
		return text;

	// Numbers and bits are SQL as they are, and so are the bytes of a binary column
	const bool isBits = Ascii::StartsWithIgnoreCase(text, "b'");
	const bool isBytes = baseType.ends_with("binary") && text.starts_with("0x");
	return IsNumericType(baseType) || isBits || isBytes ? text : SqlLiteral::Quote(text);
}


ColumnDefinition
ReadColumn(const QueryTable& rows, int row, bool isMariaDb)
{
	const std::string extra = rows.Text(row, "EXTRA");
	const std::string lowerExtra = Ascii::ToLower(extra);
	const auto hasExtra = [&](std::string_view word) { return lowerExtra.find(word) != std::string::npos; };

	ColumnDefinition column;
	column.name = rows.Text(row, "COLUMN_NAME");
	column.originalName = column.name;
	column.dataType = rows.Text(row, "COLUMN_TYPE");
	column.isNotNull = !Ascii::EqualsIgnoreCase(rows.Text(row, "IS_NULLABLE"), "YES");
	column.isAutoIncrement = hasExtra("auto_increment");
	column.isInvisible = hasExtra("invisible");
	column.comment = rows.Text(row, "COLUMN_COMMENT");
	column.charset = rows.Text(row, "CHARACTER_SET_NAME");
	column.collation = rows.Text(row, "COLLATION_NAME");
	column.srid = rows.Number(row, "SRS_ID");

	// "on update CURRENT_TIMESTAMP(3)", at the end or before another word
	constexpr std::string_view kOnUpdate = "on update ";
	if (const size_t start = lowerExtra.find(kOnUpdate); start != std::string::npos) {
		const size_t valueStart = start + kOnUpdate.size();
		column.onUpdate = extra.substr(valueStart, extra.find_first_of(" ,", valueStart) - valueStart);
	}

	// Only a generated column has an expression. MariaDB calls a stored one persistent.
	const std::string expression = rows.Text(row, "GENERATION_EXPRESSION");
	if (!expression.empty()) {
		column.generatedExpression = isMariaDb ? expression : SqlLiteral::UnescapeServerExpression(expression);
		column.isStoredGenerated = hasExtra("stored") || hasExtra("persistent");
	} else if (const std::optional<std::string> text = rows.Value(row, "COLUMN_DEFAULT"))
		column.defaultValue = DefaultClause(*text, column.dataType, lowerExtra, isMariaDb);
	return column;
}


ColumnDefinition*
FindColumn(TableDefinition& table, const std::string& name)
{
	const auto found = std::find_if(table.columns.begin(), table.columns.end(),
		[&](const ColumnDefinition& column) { return Ascii::EqualsIgnoreCase(column.name, name); });
	return found != table.columns.end() ? &*found : nullptr;
}


// One row for each column of each index
void
ReadIndexes(QuerySource& source, TableDefinition& table)
{
	const QueryTable rows = source.Query(
		"SELECT * FROM information_schema.STATISTICS "
		"WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ? "
		"ORDER BY INDEX_NAME, SEQ_IN_INDEX",
		{ table.schema, table.name });
	int keyPosition = 0;
	for (int row = 0; row < rows.RowCount(); row++) {
		const std::string name = rows.Text(row, "INDEX_NAME");
		const std::string columnName = rows.Text(row, "COLUMN_NAME");
		if (name == "PRIMARY") {
			if (ColumnDefinition* column = FindColumn(table, columnName)) {
				column->isPrimaryKey = true;
				column->keyPosition = ++keyPosition;
				column->keyPrefix = rows.Number(row, "SUB_PART");
			}
			continue;
		}

		// An expression has no column name
		if (columnName.empty() || (!table.expressionIndexes.empty() && table.expressionIndexes.back() == name)) {
			if (!table.indexes.empty() && table.indexes.back().name == name)
				table.indexes.pop_back();
			if (table.expressionIndexes.empty() || table.expressionIndexes.back() != name)
				table.expressionIndexes.push_back(name);
			continue;
		}
		if (table.indexes.empty() || table.indexes.back().name != name) {
			const std::string type = Ascii::ToUpper(rows.Text(row, "INDEX_TYPE"));
			IndexDefinition index;
			index.name = name;
			index.kind = type == "FULLTEXT" ? IndexDefinition::Kind::FullText
				: type == "SPATIAL" ? IndexDefinition::Kind::Spatial
				: rows.Number(row, "NON_UNIQUE") == 0 ? IndexDefinition::Kind::Unique : IndexDefinition::Kind::Index;
			index.comment = rows.Text(row, "INDEX_COMMENT");
			index.isHidden = rows.Text(row, "IS_VISIBLE") == "NO" || rows.Text(row, "IGNORED") == "YES";
			table.indexes.push_back(index);
		}

		// Both servers show a length of 32 for a spatial index, which cannot be written
		IndexDefinition& index = table.indexes.back();
		index.parts.push_back({ columnName,
			index.kind == IndexDefinition::Kind::Spatial ? std::nullopt : rows.Number(row, "SUB_PART"),
			rows.Text(row, "COLLATION") == "D" });
	}
}


void
ReadForeignKeys(QuerySource& source, TableDefinition& table)
{
	const QueryTable rows = source.Query(
		"SELECT k.CONSTRAINT_NAME, k.COLUMN_NAME, k.REFERENCED_TABLE_SCHEMA, k.REFERENCED_TABLE_NAME, "
		"k.REFERENCED_COLUMN_NAME, r.UPDATE_RULE, r.DELETE_RULE "
		"FROM information_schema.KEY_COLUMN_USAGE AS k "
		"JOIN information_schema.REFERENTIAL_CONSTRAINTS AS r ON r.CONSTRAINT_SCHEMA = k.CONSTRAINT_SCHEMA "
		"AND r.CONSTRAINT_NAME = k.CONSTRAINT_NAME AND r.TABLE_NAME = k.TABLE_NAME "
		"WHERE k.TABLE_SCHEMA = ? AND k.TABLE_NAME = ? AND k.REFERENCED_TABLE_NAME IS NOT NULL "
		"ORDER BY k.CONSTRAINT_NAME, k.ORDINAL_POSITION",
		{ table.schema, table.name });
	for (int row = 0; row < rows.RowCount(); row++) {
		const std::string name = rows.Text(row, "CONSTRAINT_NAME");
		if (table.foreignKeys.empty() || table.foreignKeys.back().name != name) {
			ForeignKeyDefinition key;
			key.name = name;
			const std::string schema = rows.Text(row, "REFERENCED_TABLE_SCHEMA");
			key.referencedSchema = Ascii::EqualsIgnoreCase(schema, table.schema) ? "" : schema;
			key.referencedTable = rows.Text(row, "REFERENCED_TABLE_NAME");
			key.onUpdate = rows.Text(row, "UPDATE_RULE");
			key.onDelete = rows.Text(row, "DELETE_RULE");
			table.foreignKeys.push_back(key);
		}
		table.foreignKeys.back().columns.push_back(rows.Text(row, "COLUMN_NAME"));
		table.foreignKeys.back().referencedColumns.push_back(rows.Text(row, "REFERENCED_COLUMN_NAME"));
	}
}


void
ReadTriggers(QuerySource& source, TableDefinition& table)
{
	// In the order the server runs them
	const QueryTable rows = source.Query(
		"SELECT TRIGGER_NAME, ACTION_TIMING, EVENT_MANIPULATION, DEFINER, ACTION_STATEMENT "
		"FROM information_schema.TRIGGERS "
		"WHERE EVENT_OBJECT_SCHEMA = ? AND EVENT_OBJECT_TABLE = ? "
		"ORDER BY ACTION_TIMING, EVENT_MANIPULATION, ACTION_ORDER, TRIGGER_NAME",
		{ table.schema, table.name });
	for (int row = 0; row < rows.RowCount(); row++) {
		const std::string name = rows.Text(row, "TRIGGER_NAME");
		table.triggers.push_back({ name, TriggerStatement::FromServer(table.schema, name, rows.Text(row, "ACTION_TIMING"),
			rows.Text(row, "EVENT_MANIPULATION"), table.name, rows.Value(row, "DEFINER"), rows.Text(row, "ACTION_STATEMENT")) });
	}
}


// On MariaDB a CHECK can belong to a column, and is lost when the column is written without it. It has the column's name.
void
ReadColumnChecks(QuerySource& source, TableDefinition& table)
{
	try {
		const QueryTable rows = source.Query(
			"SELECT * FROM information_schema.CHECK_CONSTRAINTS WHERE CONSTRAINT_SCHEMA = ? AND TABLE_NAME = ?",
			{ table.schema, table.name });
		for (int row = 0; row < rows.RowCount(); row++) {
			// Older versions do not say which kind it is
			if (rows.HasColumn("LEVEL") && !Ascii::EqualsIgnoreCase(rows.Text(row, "LEVEL"), "Column"))
				continue;
			if (ColumnDefinition* column = FindColumn(table, rows.Text(row, "CONSTRAINT_NAME")))
				column->check = rows.Text(row, "CHECK_CLAUSE");
		}
	} catch (const DbError& error) {
		// The oldest versions do not have this list
		if (error.IsConnectionLost())
			throw;
	}
}

} // namespace


std::vector<std::string>
TableReader::ReadEngines(QuerySource& source)
{
	const QueryTable rows = source.Query("SHOW ENGINES");
	std::vector<std::string> engines;
	for (int row = 0; row < rows.RowCount(); row++) {
		const std::string support = rows.Text(row, "Support");
		if (support == "YES" || support == "DEFAULT")
			engines.push_back(rows.Text(row, "Engine"));
	}
	std::sort(engines.begin(), engines.end(), Ascii::LessIgnoreCase());
	return engines;
}


std::vector<CollationInfo>
TableReader::ReadCollations(QuerySource& source)
{
	const QueryTable charsets = source.Query("SELECT CHARACTER_SET_NAME, DEFAULT_COLLATE_NAME FROM information_schema.CHARACTER_SETS");
	std::map<std::string, std::string> defaults;
	for (int row = 0; row < charsets.RowCount(); row++)
		defaults[charsets.Text(row, "CHARACTER_SET_NAME")] = charsets.Text(row, "DEFAULT_COLLATE_NAME");

	// Newer versions of MariaDB have collations for several character sets. Their whole name is in another column.
	const QueryTable rows = source.Query("SELECT * FROM information_schema.COLLATION_CHARACTER_SET_APPLICABILITY");
	std::vector<CollationInfo> collations;
	for (int row = 0; row < rows.RowCount(); row++) {
		const std::string charset = rows.Text(row, "CHARACTER_SET_NAME");
		const std::string name = rows.Text(row, rows.HasColumn("FULL_COLLATION_NAME") ? "FULL_COLLATION_NAME" : "COLLATION_NAME");
		if (!charset.empty())
			collations.push_back({ name, charset, defaults[charset] == name });
	}
	std::sort(collations.begin(), collations.end(), [](const CollationInfo& left, const CollationInfo& right) {
		return std::tie(left.charset, left.name) < std::tie(right.charset, right.name);
	});
	return collations;
}


TableDefinition
TableReader::ReadTable(QuerySource& source, const std::string& schema, const std::string& table, bool isMariaDb)
{
	TableDefinition definition;
	definition.schema = schema;
	definition.name = table;
	definition.isMariaDb = isMariaDb;

	// The options
	const QueryTable options = source.Query(
		"SELECT ENGINE, TABLE_COLLATION, AUTO_INCREMENT, TABLE_COMMENT FROM information_schema.TABLES "
		"WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ?",
		{ schema, table });
	if (options.RowCount() == 0)
		throw DesignError("There is no table \"" + table + "\" in the schema \"" + schema + "\" (or you may not see it).");
	definition.engine = options.Text(0, "ENGINE");
	definition.autoIncrement = options.Number(0, "AUTO_INCREMENT");
	definition.comment = options.Text(0, "TABLE_COMMENT");

	// The name of a collation starts with its character set
	definition.collation = options.Text(0, "TABLE_COLLATION");
	definition.charset = definition.collation.substr(0, definition.collation.find('_'));

	const QueryTable columns = source.Query(
		"SELECT * FROM information_schema.COLUMNS WHERE TABLE_SCHEMA = ? AND TABLE_NAME = ? ORDER BY ORDINAL_POSITION",
		{ schema, table });
	for (int row = 0; row < columns.RowCount(); row++)
		definition.columns.push_back(ReadColumn(columns, row, isMariaDb));
	ReadIndexes(source, definition);
	ReadForeignKeys(source, definition);
	ReadTriggers(source, definition);
	if (isMariaDb)
		ReadColumnChecks(source, definition);
	return definition;
}

} // namespace spyhop
