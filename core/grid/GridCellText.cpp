#include "core/grid/GridCellText.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <numeric>

#include "core/text/Ascii.h"
#include "core/text/NumberText.h"
#include "core/text/Utf8.h"

namespace spyhop::GridCellText {

namespace {

constexpr std::string_view kLineBreakSymbol = "↵";


// The number in the raw bytes of a BIT value (at most 8 bytes, the highest first)
uint64_t
BitValue(std::string_view bytes)
{
	uint64_t value = 0;
	for (const char byte : bytes)
		value = (value << 8) | static_cast<unsigned char>(byte);
	return value;
}


// The text of a value that is not NULL, before it is shortened for the screen
std::string
FullText(std::string_view value, const ResultColumn& column)
{
	if (column.kind == ValueKind::Binary)
		return "<binary " + NumberText::WithThousands(value.size()) + " bytes>";
	if (column.kind == ValueKind::Bit)
		return std::to_string(BitValue(value));
	return std::string(value);
}


// ---- Sorting ----


double
ParseNumber(std::string_view text)
{
	double number = 0;
	std::from_chars(text.data(), text.data() + text.size(), number);
	return number;
}


// "[-]hours:minutes:seconds[.fraction]" in seconds
double
ParseTime(std::string_view text)
{
	const bool isNegative = text.starts_with('-');
	if (isNegative)
		text.remove_prefix(1);
	double seconds = 0;
	while (true) {
		const size_t colon = text.find(':');
		seconds = seconds * 60 + ParseNumber(text.substr(0, colon));
		if (colon == std::string_view::npos)
			return isNegative ? -seconds : seconds;
		text.remove_prefix(colon + 1);
	}
}


// Compares two numbers whose digits go beyond what a double can tell apart (BIGINT and DECIMAL). Both have the same sign.
// Returns less than, equal to or more than zero.
int
CompareDigits(std::string_view left, std::string_view right)
{
	// Numbers written with an exponent come from DOUBLE, where the double is all there is
	if (left.find_first_of("eE") != std::string_view::npos || right.find_first_of("eE") != std::string_view::npos)
		return 0;

	const bool isNegative = left.starts_with('-');
	std::string_view whole[2], fraction[2];
	for (int side = 0; side < 2; side++) {
		std::string_view text = side == 0 ? left : right;
		text.remove_prefix(std::min(text.find_first_not_of("-+0"), text.size()));
		const size_t point = std::min(text.find('.'), text.size());
		whole[side] = text.substr(0, point);
		fraction[side] = text.substr(std::min(point + 1, text.size()));
		fraction[side] = fraction[side].substr(0, fraction[side].find_last_not_of('0') + 1);
	}

	// More digits in front of the point is the bigger number; with as many, the digits decide
	int order = whole[0].size() != whole[1].size() ? (whole[0].size() < whole[1].size() ? -1 : 1) : whole[0].compare(whole[1]);
	if (order == 0)
		order = fraction[0].compare(fraction[1]);
	return isNegative ? -order : order;
}


// A row's value prepared for sorting, so numbers and times are parsed once and not at every comparison
struct SortKey {
	CellValue value;
	double number = 0;
};


bool
IsLess(const SortKey& left, const SortKey& right, ValueKind kind)
{
	if (!left.value || !right.value)
		return !left.value && right.value;

	switch (kind) {
		case ValueKind::Number:
			if (left.number != right.number)
				return left.number < right.number;
			return CompareDigits(*left.value, *right.value) < 0;
		case ValueKind::Time:
			return left.number < right.number;
		case ValueKind::Bit:
			return BitValue(*left.value) < BitValue(*right.value);
		case ValueKind::DateTime:
		case ValueKind::Binary:
			return *left.value < *right.value;
		case ValueKind::Text:
			break;
	}
	return Ascii::LessIgnoreCase()(*left.value, *right.value);
}

} // namespace


std::string
DisplayText(const CellValue& value, const ResultColumn& column)
{
	if (!value)
		return "NULL";
	if (column.kind == ValueKind::Binary || column.kind == ValueKind::Bit)
		return FullText(*value, column);

	// Shorten first, so a value of many megabytes is not copied
	const std::string_view shown = Utf8::FirstCharacters(*value, kMaxDisplayLength);
	std::string text;
	text.reserve(shown.size() + 3);
	for (size_t i = 0; i < shown.size(); i++) {
		if (shown[i] != '\r' && shown[i] != '\n') {
			text += shown[i];
			continue;
		}

		// CR LF is one line break
		if (shown[i] == '\r' && i + 1 < shown.size() && shown[i + 1] == '\n')
			i++;
		text += kLineBreakSymbol;
	}
	if (shown.size() < value->size())
		text += "…";
	return text;
}


std::string
ClipboardText(const CellValue& value, const ResultColumn& column)
{
	return value ? FullText(*value, column) : std::string();
}


std::vector<int>
SortedRows(int rowCount, const std::function<CellValue(int row)>& valueOf, const ResultColumn& column, bool descending)
{
	std::vector<SortKey> keys(std::max(0, rowCount));
	for (int row = 0; row < rowCount; row++) {
		SortKey& key = keys[row];
		key.value = valueOf(row);
		if (key.value && column.kind == ValueKind::Number)
			key.number = ParseNumber(*key.value);
		else if (key.value && column.kind == ValueKind::Time)
			key.number = ParseTime(*key.value);
	}

	std::vector<int> rows(keys.size());
	std::iota(rows.begin(), rows.end(), 0);
	std::stable_sort(rows.begin(), rows.end(), [&](int left, int right) {
		return descending ? IsLess(keys[right], keys[left], column.kind) : IsLess(keys[left], keys[right], column.kind);
	});
	return rows;
}

} // namespace spyhop::GridCellText
