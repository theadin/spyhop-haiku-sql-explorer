#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/model/ResultSet.h"

namespace spyhop {

// CSV text read as a table. The text counts as CSV when it reads as at least 2 lines with the same number of fields, 2 or
// more, separated by commas, semicolons or tabs, with the quoting of RFC 4180.
struct CsvTable {
	char separator = ',';
	std::vector<std::vector<std::string>> rows;

	// A quick look at the first line only
	static bool MightBeCsv(std::string_view text);

	// When several separators work, the one with the most columns wins
	static std::optional<CsvTable> Parse(std::string_view text);

	// "comma", "semicolon" or "tab"
	std::string SeparatorName() const;

	// The table for the results grid. Columns without a title are called "Column 1", "Column 2" and so on.
	std::shared_ptr<ResultSet> ToResultSet(bool isFirstLineHeader) const;
};

} // namespace spyhop
