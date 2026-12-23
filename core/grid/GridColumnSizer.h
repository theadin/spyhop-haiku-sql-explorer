#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/grid/GridLayout.h"
#include "core/model/ResultColumn.h"

// Works out how wide a column of the results grid starts out: wide enough for its header and for the widest value of the
// first rows. The caller measures the texts, because that needs the fonts of the UI.
namespace spyhop::GridColumnSizer {

// The texts are drawn in different fonts
enum class TextKind {
	Header,			// a column name
	HeaderType,		// the column type next to the name
	Cell
};

using Measure = std::function<double(const std::string& text, TextKind kind)>;

// How many rows from the top are looked at
inline constexpr int kSampleRowCount = 100;

// Longer values are measured up to here: more is wider than the widest column anyway
inline constexpr size_t kMaxMeasuredLength = 200;

// The type shown next to a column name, in lower case like in the schema tree: "int", "bigint unsigned"
std::string HeaderTypeText(std::string_view typeName);

// The starting width of a column. When the user asks to fit a column to its content, pass a bigger limit for both the width
// and the measured length.
double Size(const ResultColumn& column, const std::vector<CellValue>& sampleValues, const Measure& measure,
	double maxWidth = GridLayout::kMaxColumnWidth, size_t maxTextLength = kMaxMeasuredLength);

} // namespace spyhop::GridColumnSizer
