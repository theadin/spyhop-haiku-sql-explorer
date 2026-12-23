#pragma once

#include <string>
#include <vector>

#include "core/db/QueryTable.h"
#include "core/designer/TableDefinition.h"

namespace spyhop {

struct CollationInfo {
	std::string name;
	std::string charset;
	bool isDefault = false;
};


// Reads what the table designer needs. All functions wait for the server and throw DbError.
namespace TableReader {

// The storage engines that can be used
std::vector<std::string> ReadEngines(QuerySource& source);

// By character set and name
std::vector<CollationInfo> ReadCollations(QuerySource& source);

// Everything of a table that the designer shows or has to keep. Throws DesignError when there is no such table.
TableDefinition ReadTable(QuerySource& source, const std::string& schema, const std::string& table, bool isMariaDb);

} // namespace TableReader

} // namespace spyhop
