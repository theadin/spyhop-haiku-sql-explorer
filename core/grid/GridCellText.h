#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/model/ResultColumn.h"

// The text of a result cell in each place it appears, and the order of cells when a column is sorted
namespace spyhop::GridCellText {

// Longer values are shortened on screen; the full value is copied
inline constexpr size_t kMaxDisplayLength = 2000;

// The text a cell shows: "NULL", "<binary 3 bytes>", long text shortened, line breaks as a symbol so the row stays one
// line high
std::string DisplayText(const CellValue& value, const ResultColumn& column);

// The text that is copied: the full value, and NULL as empty text
std::string ClipboardText(const CellValue& value, const ResultColumn& column);

// The row numbers in the order that sorts a column: NULL first, numbers and times by value, text without regard to letter
// case. Descending is the reverse. Rows with equal values keep their order.
std::vector<int> SortedRows(int rowCount, const std::function<CellValue(int row)>& valueOf, const ResultColumn& column,
	bool descending);

} // namespace spyhop::GridCellText
