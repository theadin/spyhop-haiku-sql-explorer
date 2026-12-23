#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/completion/SchemaCompletionCache.h"
#include "core/db/QueryTable.h"
#include "core/model/Metadata.h"

namespace spyhop {

// Reads what the server has: schemas, tables, columns, routines and so on. It only reads. All functions wait for the
// server, so they are called on the metadata worker's thread, and they throw DbError.
class MetadataService : public SchemaMetadataSource {
public:
	explicit MetadataService(QuerySource& source);

	// "8.0.36" or "10.11.6-MariaDB". See IsMariaDbVersion.
	std::string GetServerVersion();

	std::vector<SchemaInfo> GetSchemas() override;

	// Tables and views
	std::vector<TableInfo> GetTables(const std::string& schema) override;
	std::vector<RoutineInfo> GetRoutines(const std::string& schema);
	std::vector<TriggerInfo> GetTriggers(const std::string& schema);
	std::vector<EventInfo> GetEvents(const std::string& schema);

	// The columns of a table or view, in table order
	std::vector<ColumnSummary> GetColumns(const std::string& schema, const std::string& table);

	// The primary key columns in key order; none when the table has no primary key
	std::vector<std::string> GetPrimaryKeyColumns(const std::string& schema, const std::string& table);

	// The columns of a table that can be written: all but the generated ones
	std::vector<std::string> GetWritableColumns(const std::string& schema, const std::string& table);

	// The names of all columns of all tables
	std::vector<TableColumnName> GetAllColumnNames(const std::string& schema) override;

	// All foreign keys of the schema's tables. A key of several columns is one link.
	std::vector<ForeignKeyLink> GetForeignKeyLinks(const std::string& schema) override;

	enum class ObjectKind {
		Table,
		View,
		Procedure,
		Function,
		Trigger,
		Event
	};

	// The CREATE statement of an object. Empty when the server shows none, which it does for routines the user may not read.
	std::optional<std::string> GetCreateStatement(ObjectKind kind, const std::string& schema, const std::string& name);

	// About how many rows a table has. For InnoDB this can be far off. Empty for a view and for a table that does not exist.
	std::optional<int64_t> GetTableRowEstimate(const std::string& schema, const std::string& table);

	// The columns and indexes of a table. Empty when it does not exist.
	std::optional<TableTuningInfo> GetTuningInfo(const std::string& schema, const std::string& table);

private:
	QuerySource& fSource;
};

} // namespace spyhop
