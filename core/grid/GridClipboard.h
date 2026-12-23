#pragma once

#include <functional>
#include <string>

#include "core/grid/GridSelection.h"

// Builds the text of a copy from the results grid. The texts of the cells and column names come from the caller.
namespace spyhop::GridClipboard {

enum class Format {
	Tsv,	// tab separated: what spreadsheets paste into separate cells. A field with a tab, quote or line break is quoted.
	Csv		// comma separated, quoted as in RFC 4180, with CR LF between lines on every system
};

using CellText = std::function<std::string(int row, int column)>;
using ColumnName = std::function<std::string(int column)>;

// The selected cells. One cell without headers is its plain value. Otherwise a block of the columns and rows that have a
// selected cell, with an empty field where a cell inside that block is not selected. Empty when nothing is selected.
std::string BuildSelection(const GridSelection& selection, const CellText& cellText, const ColumnName& columnName,
	bool withHeaders, Format format);

// Every row and column of the table
std::string BuildTable(int rowCount, int columnCount, const CellText& cellText, const ColumnName& columnName,
	bool withHeaders, Format format);

// One field of a CSV line, in quotes when it needs them
std::string QuoteCsv(const std::string& field);

} // namespace spyhop::GridClipboard
