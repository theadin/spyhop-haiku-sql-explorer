#include "core/grid/GridColumnSizer.h"

#include <algorithm>
#include <utility>

#include "core/grid/GridCellText.h"
#include "core/text/Ascii.h"
#include "core/text/Utf8.h"

namespace spyhop::GridColumnSizer {

namespace {

// Only the longest texts are measured: the longest by character count is almost always the widest
constexpr size_t kMeasuredTexts = 3;

// Space around the text: a cell has padding and a grid line; a header has padding and room for the sort arrow and the
// resize grip
constexpr double kCellExtraWidth = 20;
constexpr double kHeaderExtraWidth = 32;

// Space between the column name and its type
constexpr double kHeaderTypeGap = 6;

} // namespace


std::string
HeaderTypeText(std::string_view typeName)
{
	return Ascii::ToLower(Ascii::Trim(typeName));
}


double
Size(const ResultColumn& column, const std::vector<CellValue>& sampleValues, const Measure& measure, double maxWidth,
	size_t maxTextLength)
{
	// The header: the name, and the type behind it when there is one
	double width = measure(column.name, TextKind::Header) + kHeaderExtraWidth;
	const std::string typeText = HeaderTypeText(column.typeName);
	if (!typeText.empty())
		width += kHeaderTypeGap + measure(typeText, TextKind::HeaderType);

	// The texts as the cells show them, each once, with their number of characters
	std::vector<std::pair<size_t, std::string>> texts;
	for (const CellValue& value : sampleValues) {
		const std::string shown = GridCellText::DisplayText(value, column);
		const std::string_view cut = Utf8::FirstCharacters(shown, maxTextLength);
		texts.emplace_back(Utf8::CountCharacters(cut), cut);
	}
	std::sort(texts.begin(), texts.end(), std::greater<>());
	texts.erase(std::unique(texts.begin(), texts.end()), texts.end());

	for (size_t i = 0; i < std::min(texts.size(), kMeasuredTexts); i++)
		width = std::max(width, measure(texts[i].second, TextKind::Cell) + kCellExtraWidth);
	return std::clamp(width, GridLayout::kMinColumnWidth, maxWidth);
}

} // namespace spyhop::GridColumnSizer
