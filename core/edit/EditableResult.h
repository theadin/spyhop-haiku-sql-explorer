#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/db/MetadataService.h"
#include "core/model/ResultColumn.h"
#include "core/sql/SelectAnalyzer.h"

namespace spyhop {

// Whether the rows of a result can be edited, and how its columns map to the columns of a table
struct EditableResult {
	// Why they cannot, as a short phrase; empty when they can
	std::optional<std::string> readOnlyReason;
	std::string schema;
	std::string table;
	// The places of the primary key columns in the result, in key order
	std::vector<int> keyIndexes;
	// For each result column the table column it shows. Empty for one that cannot be written: an expression, a generated
	// column, or a column that is shown a second time.
	std::vector<std::optional<std::string>> targetColumns;

	bool IsEditable() const { return !readOnlyReason; }

	static EditableResult ReadOnly(const std::string& reason);

	// Matches the columns of an executed SELECT to those of its table. keyNames is the primary key in key order, and
	// writableColumns are the table's columns without the generated ones.
	static EditableResult Map(const SelectAnalysis& analysis, const std::string& schema,
		const std::vector<ResultColumn>& columns, const std::vector<std::string>& keyNames,
		const std::vector<std::string>& writableColumns);

	// Reads the SQL text, and what the server says about the table. The schema is the one the session had when the
	// statement ran. It never throws: when something goes wrong the result is read-only, with the reason.
	static EditableResult Resolve(MetadataService& metadata, const std::string& sql,
		const std::vector<ResultColumn>& columns, const std::optional<std::string>& sessionSchema);
};

} // namespace spyhop
