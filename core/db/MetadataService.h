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

	// The names of all columns of all tables
	std::vector<TableColumnName> GetAllColumnNames(const std::string& schema) override;

	// All foreign keys of the schema's tables. A key of several columns is one link.
	std::vector<ForeignKeyLink> GetForeignKeyLinks(const std::string& schema) override;

	// About how many rows a table has. For InnoDB this can be far off. Empty for a view and for a table that does not exist.
	std::optional<int64_t> GetTableRowEstimate(const std::string& schema, const std::string& table);

private:
	QuerySource& fSource;
};

} // namespace spyhop
