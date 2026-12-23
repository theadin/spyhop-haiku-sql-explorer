#include "core/designer/TableDdl.h"

#include <algorithm>
#include <map>
#include <set>

#include "core/designer/TriggerStatement.h"
#include "core/sql/SqlIdentifier.h"
#include "core/sql/SqlLiteral.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

using Part = IndexDefinition::Part;
using NameSet = std::set<std::string, Ascii::LessIgnoreCase>;

// The names on the server of the columns that were renamed, by their new names
using RenameMap = std::map<std::string, std::string, Ascii::LessIgnoreCase>;


bool
IsBlank(const std::string& text)
{
	return Ascii::Trim(text).empty();
}


std::string
Join(const std::vector<std::string>& texts, const std::string& separator)
{
	std::string joined;
	for (size_t i = 0; i < texts.size(); i++)
		joined += (i > 0 ? separator : "") + texts[i];
	return joined;
}


template<typename Item, typename Predicate>
bool
Contains(const std::vector<Item>& items, Predicate matches)
{
	return std::any_of(items.begin(), items.end(), matches);
}


// Only text has a character set. One that a number had as text before would be an error.
bool
IsTextType(const std::string& type)
{
	const std::string word = Ascii::ToLower(Ascii::Trim(type.substr(0, type.find('('))));
	return word.find("char") != std::string::npos || word.find("text") != std::string::npos || word.starts_with("enum")
		|| word.starts_with("set");
}


// #pragma mark - Columns


// Everything behind the name
std::string
ColumnBody(const ColumnDefinition& column, const TableDefinition& table)
{
	std::string sql(Ascii::Trim(column.dataType));

	// The character set only when it is not that of the table
	const bool isOtherCharset = !column.charset.empty() && !Ascii::EqualsIgnoreCase(column.charset, table.charset);
	const bool isOtherCollation = !column.collation.empty() && !Ascii::EqualsIgnoreCase(column.collation, table.collation);
	if (IsTextType(column.dataType) && (isOtherCharset || isOtherCollation)) {
		sql += column.charset.empty() ? "" : " CHARACTER SET " + column.charset;
		sql += column.collation.empty() ? "" : " COLLATE " + column.collation;
	}

	if (column.IsGenerated()) {
		sql += " GENERATED ALWAYS AS (" + std::string(Ascii::Trim(column.generatedExpression)) + ") "
			+ (column.isStoredGenerated ? "STORED" : "VIRTUAL");
	}

	// MariaDB accepts neither NULL nor NOT NULL for a generated column
	if (!column.IsGenerated() || !table.isMariaDb)
		sql += column.isNotNull ? " NOT NULL" : " NULL";
	if (column.srid && !table.isMariaDb)
		sql += " SRID " + std::to_string(*column.srid);

	if (!column.IsGenerated()) {
		sql += IsBlank(column.defaultValue) ? "" : " DEFAULT " + std::string(Ascii::Trim(column.defaultValue));
		sql += IsBlank(column.onUpdate) ? "" : " ON UPDATE " + std::string(Ascii::Trim(column.onUpdate));
		sql += column.isAutoIncrement ? " AUTO_INCREMENT" : "";
	}
	sql += column.isInvisible ? " INVISIBLE" : "";
	sql += IsBlank(column.comment) ? "" : " COMMENT " + SqlLiteral::Quote(column.comment);

	// The check names the column itself, which may have another name now
	if (!column.check.empty() && table.isMariaDb) {
		const std::string oldName = SqlIdentifier::Quote(column.originalName.value_or(column.name));
		sql += " CHECK (" + Ascii::ReplaceAll(column.check, oldName, SqlIdentifier::Quote(column.name)) + ")";
	}
	return sql;
}


// The columns of the primary key, in the order of the key: first those that were in it on the server, then the new ones
std::vector<const ColumnDefinition*>
KeyColumns(const TableDefinition& table)
{
	std::vector<const ColumnDefinition*> columns;
	for (const ColumnDefinition& column : table.columns) {
		if (column.isPrimaryKey)
			columns.push_back(&column);
	}
	std::stable_sort(columns.begin(), columns.end(), [](const ColumnDefinition* left, const ColumnDefinition* right) {
		return left->keyPosition != 0 && (right->keyPosition == 0 || left->keyPosition < right->keyPosition);
	});
	return columns;
}


std::string
PrimaryKey(const std::vector<const ColumnDefinition*>& columns)
{
	std::vector<std::string> names;
	for (const ColumnDefinition* column : columns) {
		names.push_back(SqlIdentifier::Quote(column->name)
			+ (column->keyPrefix ? "(" + std::to_string(*column->keyPrefix) + ")" : ""));
	}
	return "PRIMARY KEY (" + Join(names, ", ") + ")";
}


// Which of the columns that were on the server already can stay where they are. It is the longest run of columns that are
// still in their old order, so as few as possible have to be moved.
std::set<const ColumnDefinition*>
ColumnsThatStay(const TableDefinition& original, const TableDefinition& edited)
{
	struct Step {
		const ColumnDefinition* column;
		size_t oldPlace;
		int length = 1;
		int previous = -1;
	};
	std::vector<Step> steps;
	for (const ColumnDefinition& column : edited.columns) {
		for (size_t place = 0; column.originalName && place < original.columns.size(); place++) {
			if (Ascii::EqualsIgnoreCase(original.columns[place].name, *column.originalName))
				steps.push_back({ &column, place });
		}
	}

	// For each column the longest run that ends with it
	int best = -1;
	for (int i = 0; i < static_cast<int>(steps.size()); i++) {
		for (int j = 0; j < i; j++) {
			if (steps[j].oldPlace < steps[i].oldPlace && steps[j].length >= steps[i].length) {
				steps[i].length = steps[j].length + 1;
				steps[i].previous = j;
			}
		}
		if (best < 0 || steps[i].length > steps[best].length)
			best = i;
	}
	std::set<const ColumnDefinition*> stay;
	for (; best >= 0; best = steps[best].previous)
		stay.insert(steps[best].column);
	return stay;
}


void
AddColumnChanges(const TableDefinition& original, const TableDefinition& edited, std::vector<std::string>& clauses)
{
	// Those that are gone
	for (const ColumnDefinition& column : original.columns) {
		if (!Contains(edited.columns, [&](const ColumnDefinition& other) {
				return other.originalName && Ascii::EqualsIgnoreCase(*other.originalName, column.name);
			})) {
			clauses.push_back("DROP COLUMN " + SqlIdentifier::Quote(column.name));
		}
	}

	// The server puts the columns into place in this order, so the one before is always there already
	const std::set<const ColumnDefinition*> stay = ColumnsThatStay(original, edited);
	for (size_t i = 0; i < edited.columns.size(); i++) {
		const ColumnDefinition& column = edited.columns[i];
		const std::string definition = TableDdl::Column(column, edited);
		const std::string place = i == 0 ? " FIRST" : " AFTER " + SqlIdentifier::Quote(edited.columns[i - 1].name);
		if (!column.originalName) {
			clauses.push_back("ADD COLUMN " + definition + place);
			continue;
		}

		// Both are written for the edited table, so its own character set makes no difference
		const auto old = std::find_if(original.columns.begin(), original.columns.end(), [&](const ColumnDefinition& other) {
			return Ascii::EqualsIgnoreCase(other.name, *column.originalName);
		});
		const bool isRenamed = column.name != *column.originalName;
		const bool isMoved = !stay.contains(&column);
		if (!isRenamed && !isMoved && old != original.columns.end() && ColumnBody(*old, edited) == ColumnBody(column, edited))
			continue;
		clauses.push_back((isRenamed ? "CHANGE COLUMN " + SqlIdentifier::Quote(*column.originalName) + " " : "MODIFY COLUMN ")
			+ definition + (isMoved ? place : ""));
	}
}


// #pragma mark - Indexes and foreign keys


std::string
Index(const IndexDefinition& index, bool isMariaDb)
{
	static const char* const kKeywords[] = { "INDEX", "UNIQUE INDEX", "FULLTEXT INDEX", "SPATIAL INDEX" };
	std::vector<std::string> parts;
	for (const Part& part : index.parts) {
		parts.push_back(SqlIdentifier::Quote(part.column)
			+ (part.prefixLength ? "(" + std::to_string(*part.prefixLength) + ")" : "") + (part.isDescending ? " DESC" : ""));
	}
	return std::string(kKeywords[static_cast<int>(index.kind)]) + " " + SqlIdentifier::Quote(index.name) + " ("
		+ Join(parts, ", ") + ")" + (index.comment.empty() ? "" : " COMMENT " + SqlLiteral::Quote(index.comment))
		+ (index.isHidden ? (isMariaDb ? " IGNORED" : " INVISIBLE") : "");
}


std::string
ForeignKey(const ForeignKeyDefinition& key, const std::string& schema)
{
	return "CONSTRAINT " + SqlIdentifier::Quote(key.name) + " FOREIGN KEY (" + SqlIdentifier::QuoteList(key.columns)
		+ ") REFERENCES " + SqlIdentifier::Qualified(IsBlank(key.referencedSchema) ? schema : key.referencedSchema, key.referencedTable)
		+ " (" + SqlIdentifier::QuoteList(key.referencedColumns) + ") ON DELETE " + key.onDelete + " ON UPDATE " + key.onUpdate;
}


std::string
OldName(const std::string& name, const RenameMap& renames)
{
	const auto found = renames.find(name);
	return found != renames.end() ? found->second : name;
}


bool
IsSameIndex(const IndexDefinition& old, const IndexDefinition& edited, const RenameMap& renames)
{
	return Ascii::EqualsIgnoreCase(old.name, edited.name) && old.kind == edited.kind
		&& std::equal(old.parts.begin(), old.parts.end(), edited.parts.begin(), edited.parts.end(),
			[&](const Part& left, const Part& right) {
				return Ascii::EqualsIgnoreCase(left.column, OldName(right.column, renames))
					&& left.prefixLength == right.prefixLength && left.isDescending == right.isDescending;
			});
}


bool
IsSameForeignKey(const ForeignKeyDefinition& old, const ForeignKeyDefinition& edited, const TableDefinition& original,
	const RenameMap& renames)
{
	// A key can point at its own table; the server renames those columns too
	const auto schemaOf = [&](const ForeignKeyDefinition& key) {
		return IsBlank(key.referencedSchema) ? original.schema : key.referencedSchema;
	};
	const bool isOwnTable = Ascii::EqualsIgnoreCase(schemaOf(old), original.schema)
		&& Ascii::EqualsIgnoreCase(old.referencedTable, original.name);
	const auto isSameName = [&](const std::string& left, const std::string& right) {
		return Ascii::EqualsIgnoreCase(left, OldName(right, renames));
	};
	const auto isSameReference = [&](const std::string& left, const std::string& right) {
		return isOwnTable ? isSameName(left, right) : Ascii::EqualsIgnoreCase(left, right);
	};
	return Ascii::EqualsIgnoreCase(old.name, edited.name)
		&& std::equal(old.columns.begin(), old.columns.end(), edited.columns.begin(), edited.columns.end(), isSameName)
		&& Ascii::EqualsIgnoreCase(schemaOf(old), schemaOf(edited))
		&& Ascii::EqualsIgnoreCase(old.referencedTable, edited.referencedTable)
		&& std::equal(old.referencedColumns.begin(), old.referencedColumns.end(), edited.referencedColumns.begin(),
			edited.referencedColumns.end(), isSameReference)
		&& old.onDelete == edited.onDelete && old.onUpdate == edited.onUpdate;
}


// #pragma mark - Options and triggers


// For CREATE TABLE, which starts from nothing, and for ALTER TABLE
void
AddOptions(const TableDefinition& original, const TableDefinition& edited, std::vector<std::string>& clauses)
{
	const auto isChanged = [](const std::string& before, const std::string& after) {
		return !after.empty() && !Ascii::EqualsIgnoreCase(before, after);
	};
	if (isChanged(original.engine, edited.engine))
		clauses.push_back("ENGINE = " + edited.engine);

	// This is only for columns that are added later. The text that is there stays as it is.
	if (isChanged(original.charset, edited.charset)) {
		clauses.push_back("DEFAULT CHARACTER SET = " + edited.charset
			+ (edited.collation.empty() ? "" : " COLLATE = " + edited.collation));
	} else if (isChanged(original.collation, edited.collation))
		clauses.push_back("COLLATE = " + edited.collation);
	if (original.comment != edited.comment)
		clauses.push_back("COMMENT = " + SqlLiteral::Quote(edited.comment));
	if (edited.autoIncrement.value_or(0) > 0 && edited.autoIncrement != original.autoIncrement)
		clauses.push_back("AUTO_INCREMENT = " + std::to_string(*edited.autoIncrement));
}


bool
IsSameTrigger(const TriggerDefinition& left, const TriggerDefinition& right)
{
	return left.originalName && right.originalName && *left.originalName == *right.originalName
		&& TriggerStatement::IsSame(left.sql, right.sql);
}


// For this table, which may have a new name by now
std::string
CreateTrigger(const TriggerDefinition& trigger, const TableDefinition& table)
{
	std::string sql = TriggerStatement::Build(*TriggerStatement::Read(trigger.sql), table.schema, table.name);
	while (!sql.empty() && (Ascii::IsSpace(sql.back()) || sql.back() == ';'))
		sql.pop_back();
	return sql;
}


std::string
AlterTable(const std::string& schema, const std::string& name, const std::vector<std::string>& clauses)
{
	return "ALTER TABLE " + SqlIdentifier::Qualified(schema, name) + "\n  " + Join(clauses, ",\n  ");
}


// #pragma mark - Checks


void
CheckIndexes(const TableDefinition& table, const NameSet& columnNames)
{
	NameSet names;
	for (const IndexDefinition& index : table.indexes) {
		if (IsBlank(index.name))
			throw DesignError("Every index needs a name.");
		if (!names.insert(index.name).second)
			throw DesignError("The index name \"" + index.name + "\" is used more than once.");
		if (index.parts.empty())
			throw DesignError("Index \"" + index.name + "\" needs at least one column.");
		for (const Part& part : index.parts) {
			if (!columnNames.contains(part.column))
				throw DesignError("Index \"" + index.name + "\" uses the column \"" + part.column + "\", which the table does not have.");
		}
	}
}


void
CheckForeignKeys(const TableDefinition& table, const NameSet& columnNames)
{
	NameSet names;
	for (const ForeignKeyDefinition& key : table.foreignKeys) {
		const std::string title = "Foreign key \"" + key.name + "\"";
		if (IsBlank(key.name))
			throw DesignError("Every foreign key needs a name.");
		if (!names.insert(key.name).second)
			throw DesignError("The foreign key name \"" + key.name + "\" is used more than once.");
		if (key.columns.empty())
			throw DesignError(title + " needs at least one column.");
		if (IsBlank(key.referencedTable))
			throw DesignError(title + " needs a table to refer to.");
		if (key.columns.size() != key.referencedColumns.size())
			throw DesignError(title + " needs as many columns in the other table as in this one.");
		for (const std::string& column : key.columns) {
			if (!columnNames.contains(column))
				throw DesignError(title + " uses the column \"" + column + "\", which the table does not have.");
		}
	}
}


void
CheckTriggers(const TableDefinition& table)
{
	NameSet names;
	for (const TriggerDefinition& trigger : table.triggers) {
		const std::optional<TriggerHeader> header = TriggerStatement::Read(trigger.sql);
		if (!header) {
			throw DesignError("Trigger \"" + trigger.Name() + "\": the statement must start with CREATE TRIGGER `name` BEFORE|AFTER "
				"INSERT|UPDATE|DELETE ON `table` FOR EACH ROW, followed by what the trigger does.");
		}
		if (!header->HasBody()) {
			throw DesignError("Trigger \"" + header->name + "\" does nothing yet. Write what it should do after FOR EACH ROW, for "
				"example BEGIN ... END.");
		}
		if (!names.insert(header->name).second)
			throw DesignError("The trigger name \"" + header->name + "\" is used more than once.");
	}
}


void
Check(const TableDefinition& table)
{
	if (IsBlank(table.name))
		throw DesignError("The table needs a name.");
	if (table.columns.empty())
		throw DesignError("The table needs at least one column.");
	NameSet names;
	for (const ColumnDefinition& column : table.columns) {
		if (IsBlank(column.name))
			throw DesignError("Every column needs a name.");
		if (IsBlank(column.dataType))
			throw DesignError("Column \"" + column.name + "\" needs a data type.");
		if (!names.insert(column.name).second)
			throw DesignError("The column name \"" + column.name + "\" is used more than once.");
	}
	CheckIndexes(table, names);
	CheckForeignKeys(table, names);
	CheckTriggers(table);
}

} // namespace


// #pragma mark - TableDdl


std::string
TableDdl::Column(const ColumnDefinition& column, const TableDefinition& table)
{
	return SqlIdentifier::Quote(column.name) + " " + ColumnBody(column, table);
}


std::vector<std::string>
TableDdl::Create(const TableDefinition& table)
{
	Check(table);

	// Columns, keys and indexes
	std::vector<std::string> lines;
	for (const ColumnDefinition& column : table.columns)
		lines.push_back(Column(column, table));
	if (const std::vector<const ColumnDefinition*> key = KeyColumns(table); !key.empty())
		lines.push_back(PrimaryKey(key));
	for (const IndexDefinition& index : table.indexes)
		lines.push_back(Index(index, table.isMariaDb));
	for (const ForeignKeyDefinition& key : table.foreignKeys)
		lines.push_back(ForeignKey(key, table.schema));

	std::vector<std::string> options;
	AddOptions(TableDefinition(), table, options);
	std::vector<std::string> statements = { "CREATE TABLE " + SqlIdentifier::Qualified(table.schema, table.name) + " (\n  "
		+ Join(lines, ",\n  ") + "\n)" + (options.empty() ? "" : " " + Join(options, " ")) };
	for (const TriggerDefinition& trigger : table.triggers)
		statements.push_back(CreateTrigger(trigger, table));
	return statements;
}


std::vector<std::string>
TableDdl::Alter(const TableDefinition& original, const TableDefinition& edited)
{
	Check(edited);
	std::vector<std::string> statements;
	RenameMap renames;
	for (const ColumnDefinition& column : edited.columns) {
		if (column.originalName && !Ascii::EqualsIgnoreCase(*column.originalName, column.name))
			renames[column.name] = *column.originalName;
	}

	// Triggers that are gone or different. There is no ALTER TRIGGER.
	for (const TriggerDefinition& trigger : original.triggers) {
		if (!Contains(edited.triggers, [&](const TriggerDefinition& other) { return IsSameTrigger(trigger, other); })) {
			statements.push_back("DROP TRIGGER IF EXISTS "
				+ SqlIdentifier::Qualified(original.schema, trigger.originalName.value_or(trigger.Name())));
		}
	}

	// Foreign keys that are gone or different
	std::vector<std::string> clauses;
	for (const ForeignKeyDefinition& key : original.foreignKeys) {
		if (!Contains(edited.foreignKeys,
				[&](const ForeignKeyDefinition& other) { return IsSameForeignKey(key, other, original, renames); })) {
			clauses.push_back("DROP FOREIGN KEY " + SqlIdentifier::Quote(key.name));
		}
	}
	if (!clauses.empty())
		statements.push_back(AlterTable(original.schema, original.name, clauses));

	// Indexes and the primary key are dropped before the columns change, and added after that
	clauses.clear();
	for (const IndexDefinition& index : original.indexes) {
		if (!Contains(edited.indexes, [&](const IndexDefinition& other) { return IsSameIndex(index, other, renames); }))
			clauses.push_back("DROP INDEX " + SqlIdentifier::Quote(index.name));
	}
	const std::vector<const ColumnDefinition*> oldKey = KeyColumns(original);
	const std::vector<const ColumnDefinition*> newKey = KeyColumns(edited);
	const bool isSameKey = std::equal(oldKey.begin(), oldKey.end(), newKey.begin(), newKey.end(),
		[](const ColumnDefinition* old, const ColumnDefinition* column) {
			return column->originalName && Ascii::EqualsIgnoreCase(old->name, *column->originalName);
		});
	if (!isSameKey && !oldKey.empty())
		clauses.push_back("DROP PRIMARY KEY");
	AddColumnChanges(original, edited, clauses);
	if (!isSameKey && !newKey.empty())
		clauses.push_back("ADD " + PrimaryKey(newKey));
	for (const IndexDefinition& index : edited.indexes) {
		if (!Contains(original.indexes, [&](const IndexDefinition& other) { return IsSameIndex(other, index, renames); }))
			clauses.push_back("ADD " + Index(index, edited.isMariaDb));
	}
	AddOptions(original, edited, clauses);
	if (original.name != edited.name)
		clauses.push_back("RENAME TO " + SqlIdentifier::Qualified(edited.schema, edited.name));
	if (!clauses.empty())
		statements.push_back(AlterTable(original.schema, original.name, clauses));

	// New foreign keys and triggers, for the table under its new name
	clauses.clear();
	for (const ForeignKeyDefinition& key : edited.foreignKeys) {
		if (!Contains(original.foreignKeys,
				[&](const ForeignKeyDefinition& other) { return IsSameForeignKey(other, key, original, renames); })) {
			clauses.push_back("ADD " + ForeignKey(key, edited.schema));
		}
	}
	if (!clauses.empty())
		statements.push_back(AlterTable(edited.schema, edited.name, clauses));
	for (const TriggerDefinition& trigger : edited.triggers) {
		if (!Contains(original.triggers, [&](const TriggerDefinition& other) { return IsSameTrigger(trigger, other); }))
			statements.push_back(CreateTrigger(trigger, edited));
	}
	return statements;
}


std::string
TableDdl::Script(const std::vector<std::string>& statements)
{
	std::vector<std::string> parts;
	for (const std::string& statement : statements) {
		parts.push_back(TriggerStatement::Read(statement) ? "DELIMITER $$\n" + statement + "$$\nDELIMITER ;" : statement + ";");
	}
	return Join(parts, "\n\n");
}


bool
TableDdl::HasChanges(const TableDefinition& original, const TableDefinition& edited)
{
	try {
		return !Alter(original, edited).empty();
	} catch (const DesignError&) {
		return true;
	}
}

} // namespace spyhop
