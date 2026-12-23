#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/text/Ascii.h"

// What the server tells about its schemas, tables and columns
namespace spyhop {

struct SchemaInfo {
	std::string name;
	std::optional<std::string> characterSet;
	std::optional<std::string> collation;

	// System schemas are shown dimmed in the navigator
	bool
	IsSystem() const
	{
		for (const char* systemName : { "information_schema", "mysql", "performance_schema", "sys" }) {
			if (Ascii::EqualsIgnoreCase(name, systemName))
				return true;
		}
		return false;
	}
};


struct TableInfo {
	std::string name;
	bool isView = false;
	std::optional<std::string> engine;
	std::optional<int64_t> rowEstimate;
	std::optional<std::string> comment;
};


struct RoutineInfo {
	std::string name;
	// False for a procedure
	bool isFunction = false;
};


struct TriggerInfo {
	std::string name;
	std::string tableName;
	// INSERT, UPDATE or DELETE
	std::string event;
	// BEFORE or AFTER
	std::string timing;
};


struct EventInfo {
	std::string name;
};


// A column as the navigator shows it
struct ColumnSummary {
	std::string name;
	// The full type: "varchar(50)"
	std::string dataType;
	bool isPrimaryKey = false;
	bool isNullable = false;
};


// An index of a table
struct IndexDetail {
	struct Part {
		// Empty when the index is on an expression
		std::string column;
		// Set when only the beginning of a text is indexed
		std::optional<int64_t> prefixLength = std::nullopt;

		bool IsExpression() const { return column.empty(); }
	};

	std::string name;
	bool isUnique = false;
	// BTREE, HASH, FULLTEXT, SPATIAL or RTREE
	std::string type;
	std::vector<Part> parts;
};


// What decides how fast a table can be searched
struct TableTuningInfo {
	std::string schema;
	std::string table;
	bool isView = false;
	std::optional<int64_t> rowEstimate;
	// "Dynamic", "Compact", ...
	std::optional<std::string> rowFormat;
	std::vector<ColumnSummary> columns;
	std::vector<IndexDetail> indexes;
};


// A table and one of its columns, used to feed autocomplete
struct TableColumnName {
	std::string tableName;
	std::string columnName;
};


// A foreign key as autocomplete needs it: the table (in the schema it was loaded from) has columns that point at the
// referenced columns of the referenced table. Both column lists have the same length and are in key order.
struct ForeignKeyLink {
	std::string table;
	std::string constraintName;
	std::vector<std::string> columns;
	std::string referencedSchema;
	std::string referencedTable;
	std::vector<std::string> referencedColumns;
};


// Table and column names of one schema, as used by autocomplete. Lookups by table name ignore upper and lower case.
struct SchemaObjects {
	// Tables and views, in the order the server listed them
	std::vector<std::string> tableNames;

	// The names in tableNames that are views
	std::set<std::string, Ascii::LessIgnoreCase> viewNames;

	// Column names per table, in column order
	std::map<std::string, std::vector<std::string>, Ascii::LessIgnoreCase> columnsByTable;

	// The foreign keys of this schema's tables
	std::vector<ForeignKeyLink> foreignKeys;

	// False for the first copy of a schema, which holds the table and view names only because the columns are still being
	// read. That copy is good enough for autocomplete, but it is not written to the cache file.
	bool isComplete = true;
};

} // namespace spyhop
