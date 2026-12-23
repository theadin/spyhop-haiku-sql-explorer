// Ported from GridCellTextTests.cs in the C# app. New here: sorting the server's own text by value.
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "core/grid/GridCellText.h"
#include "core/grid/GridClipboard.h"
#include "core/grid/GridColumnSizer.h"

using namespace spyhop;
using GridCellText::ClipboardText;
using GridCellText::DisplayText;
using GridClipboard::Format;
using GridColumnSizer::TextKind;
using Values = std::vector<CellValue>;

namespace {

const ResultColumn kText{ "c", "TEXT", ValueKind::Text };
const ResultColumn kBlob{ "c", "BLOB", ValueKind::Binary };
const ResultColumn kBit{ "c", "BIT", ValueKind::Bit };


// The values in sorted order, with NULL written as "NULL"
std::vector<std::string>
Sorted(const Values& values, ValueKind kind, bool descending = false)
{
	const std::vector<int> rows = GridCellText::SortedRows(static_cast<int>(values.size()),
		[&](int row) { return values[row]; }, { "c", "", kind }, descending);
	std::vector<std::string> sorted;
	for (const int row : rows)
		sorted.push_back(values[row] ? std::string(*values[row]) : "NULL");
	return sorted;
}


// A table with "r{row}c{column}" in every cell, and a few awkward values
std::string
Cell(int row, int column)
{
	if (row == 1 && column == 1)
		return "has,comma";
	if (row == 2 && column == 0)
		return "has\ttab";
	if (row == 2 && column == 2)
		return "say \"hi\"";
	return "r" + std::to_string(row) + "c" + std::to_string(column);
}


std::string
Header(int column)
{
	return "col" + std::to_string(column);
}


// Every character is 8 wide in headers, 6 in header types and 7 in cells
double
MeasureText(const std::string& text, TextKind kind)
{
	return static_cast<double>(text.size()) * (kind == TextKind::Header ? 8 : kind == TextKind::HeaderType ? 6 : 7);
}


struct Fixture {
	GridSelection selection;

	Fixture() { selection.Reset(4, 3); }
};

} // namespace


// ---- Cell text ----

TEST_CASE("Cell text: NULL is shown as NULL but copied as empty text")
{
	CHECK(DisplayText(std::nullopt, kText) == "NULL");
	CHECK(ClipboardText(std::nullopt, kText) == "");
	CHECK(DisplayText("", kText) == "");
}

TEST_CASE("Cell text: line breaks are shown as a symbol but copied as they are")
{
	const std::string value = "line one\r\nline two\nline three\rend";
	CHECK(DisplayText(value, kText) == "line one↵line two↵line three↵end");
	CHECK(ClipboardText(value, kText) == value);
}

TEST_CASE("Cell text: long text is shortened on screen but copied in full")
{
	const std::string value(GridCellText::kMaxDisplayLength + 500, 'x');
	CHECK(DisplayText(value, kText) == std::string(GridCellText::kMaxDisplayLength, 'x') + "…");
	CHECK(ClipboardText(value, kText) == value);

	// Exactly as long as allowed is not shortened
	const std::string longest(GridCellText::kMaxDisplayLength, 'x');
	CHECK(DisplayText(longest, kText) == longest);

	// A character of more than one byte is never cut
	std::string umlauts;
	for (size_t i = 0; i < GridCellText::kMaxDisplayLength; i++)
		umlauts += "ü";
	CHECK(DisplayText(umlauts, kText) == umlauts);
	CHECK(DisplayText(umlauts + "ü", kText) == umlauts + "…");
}

TEST_CASE("Cell text: binary and BIT values")
{
	CHECK(DisplayText(std::string_view("\x01\x02\x03", 3), kBlob) == "<binary 3 bytes>");
	const std::string big(1234567, 'x');
	CHECK(DisplayText(big, kBlob) == "<binary 1,234,567 bytes>");

	CHECK(DisplayText(std::string_view("\x00", 1), kBit) == "0");
	CHECK(DisplayText(std::string_view("\x01\x05", 2), kBit) == "261");
	CHECK(ClipboardText(std::string_view("\xff\xff\xff\xff\xff\xff\xff\xff", 8), kBit) == "18446744073709551615");
}

// ---- Sorting ----

TEST_CASE("Sorting: NULL first, numbers by value")
{
	using Texts = std::vector<std::string>;
	CHECK(Sorted({ "10", std::nullopt, "9", "100", "-5" }, ValueKind::Number) == Texts{ "NULL", "-5", "9", "10", "100" });
	CHECK(Sorted({ "10", std::nullopt, "9", "100" }, ValueKind::Number, true) == Texts{ "100", "10", "9", "NULL" });
	CHECK(Sorted({ "1e20", "2.5", "1e-5", "-1e3" }, ValueKind::Number) == Texts{ "-1e3", "1e-5", "2.5", "1e20" });

	// Numbers with more digits than a double can hold
	CHECK(Sorted({ "9223372036854775807", "9223372036854775806" }, ValueKind::Number)
		== Texts{ "9223372036854775806", "9223372036854775807" });
	CHECK(Sorted({ "-9223372036854775806", "-9223372036854775807" }, ValueKind::Number)
		== Texts{ "-9223372036854775807", "-9223372036854775806" });
	CHECK(Sorted({ "0.12345678901234567892", "0.12345678901234567891" }, ValueKind::Number)
		== Texts{ "0.12345678901234567891", "0.12345678901234567892" });
	CHECK(Sorted({ "12345678901234567890.10", "12345678901234567890.1" }, ValueKind::Number)
		== Texts{ "12345678901234567890.10", "12345678901234567890.1" });
}

TEST_CASE("Sorting: times, dates, text and bytes")
{
	using Texts = std::vector<std::string>;
	CHECK(Sorted({ "100:00:00", "-01:00:00", "23:59:59.5", "23:59:59", "-838:59:59" }, ValueKind::Time)
		== Texts{ "-838:59:59", "-01:00:00", "23:59:59", "23:59:59.5", "100:00:00" });
	CHECK(Sorted({ "2024-02-01", "0000-00-00", "2023-12-31" }, ValueKind::DateTime)
		== Texts{ "0000-00-00", "2023-12-31", "2024-02-01" });
	CHECK(Sorted({ "b", "A", "C", "a" }, ValueKind::Text) == Texts{ "A", "a", "b", "C" });
	CHECK(Sorted({ "\xff", "a" }, ValueKind::Binary) == Texts{ "a", "\xff" });
	CHECK(Sorted({ "\x02", "\x01" }, ValueKind::Bit) == Texts{ "\x01", "\x02" });
}

TEST_CASE("Sorting: rows with equal values keep their order in both directions")
{
	const Values values{ "x", "a", "X", "a" };
	const auto valueOf = [&](int row) { return values[row]; };
	CHECK(GridCellText::SortedRows(4, valueOf, kText, false) == std::vector<int>{ 1, 3, 0, 2 });
	CHECK(GridCellText::SortedRows(4, valueOf, kText, true) == std::vector<int>{ 0, 2, 1, 3 });
}

// ---- Copying ----

TEST_CASE_FIXTURE(Fixture, "Copying: one cell is its plain value, with headers it is a block of two lines")
{
	selection.SelectCell(1, 1);
	CHECK(GridClipboard::BuildSelection(selection, Cell, Header, false, Format::Tsv) == "has,comma");
	CHECK(GridClipboard::BuildSelection(selection, Cell, Header, false, Format::Csv) == "has,comma");

	selection.SelectCell(3, 2);
	CHECK(GridClipboard::BuildSelection(selection, Cell, Header, true, Format::Tsv) == "col2\nr3c2");
}

TEST_CASE_FIXTURE(Fixture, "Copying: a block as tab separated text and as CSV")
{
	selection.SelectCell(1, 0);
	selection.ExtendTo(2, 2);
	CHECK(GridClipboard::BuildSelection(selection, Cell, Header, false, Format::Tsv)
		== "r1c0\thas,comma\tr1c2\n\"has\ttab\"\tr2c1\t\"say \"\"hi\"\"\"");

	selection.SelectCell(0, 1);
	selection.ExtendTo(1, 1);
	CHECK(GridClipboard::BuildSelection(selection, Cell, Header, true, Format::Csv) == "col1\r\nr0c1\r\n\"has,comma\"");
}

TEST_CASE_FIXTURE(Fixture, "Copying: cells inside the block that are not selected are empty")
{
	// Rows 0 and 2, columns 0 and 2: two of the four are not selected
	selection.SelectCell(0, 0);
	selection.ToggleCell(2, 2);
	CHECK(GridClipboard::BuildSelection(selection, Cell, Header, false, Format::Tsv) == "r0c0\t\n\t\"say \"\"hi\"\"\"");
}

TEST_CASE_FIXTURE(Fixture, "Copying: nothing selected, and the whole table")
{
	CHECK(GridClipboard::BuildSelection(selection, Cell, Header, false, Format::Tsv) == "");

	const auto cellText = [](int row, int column) { return std::to_string(row) + std::to_string(column); };
	CHECK(GridClipboard::BuildTable(2, 2, cellText, Header, false, Format::Csv) == "00,01\r\n10,11");
	CHECK(GridClipboard::BuildTable(2, 2, cellText, Header, true, Format::Csv) == "col0,col1\r\n00,01\r\n10,11");
}

// ---- Column sizing ----

TEST_CASE("Column size: as wide as the header when the values are short")
{
	// 13 * 8 (name) + 32 + 6 (gap) + 7 * 6 (type "varchar") = 184
	CHECK(GridColumnSizer::Size({ "customer_name", "VARCHAR", ValueKind::Text }, { "Ada", "Alan" }, MeasureText) == 184);
	CHECK(GridColumnSizer::HeaderTypeText("  BIGINT UNSIGNED ") == "bigint unsigned");
}

TEST_CASE("Column size: grows to the widest value within the limits")
{
	const ResultColumn column{ "n", "", ValueKind::Text };
	const std::string wide(40, 'w');
	const std::string wider(300, 'w');
	const std::string widest(500, 'w');
	CHECK(GridColumnSizer::Size(column, { "short", wide, "medium sized text" }, MeasureText) == 40 * 7 + 20);
	CHECK(GridColumnSizer::Size(column, { widest }, MeasureText) == GridLayout::kMaxColumnWidth);
	CHECK(GridColumnSizer::Size({ "", "", ValueKind::Text }, {}, [](const std::string&, TextKind) { return 1.0; })
		== GridLayout::kMinColumnWidth);

	// A column fitted by the user can go beyond the automatic limit
	CHECK(GridColumnSizer::Size(column, { wider }, MeasureText, GridLayout::kMaxResizedColumnWidth, 1000) == 300 * 7 + 20);
}

TEST_CASE("Column size: values are measured as the cells show them")
{
	// The line break is shown as one symbol of three bytes, and MeasureText counts bytes
	const std::string value = std::string(20, 'x') + "\r\n" + std::string(12, 'y');
	CHECK(GridColumnSizer::Size({ "a", "", ValueKind::Text }, { std::nullopt, value }, MeasureText) == (20 + 3 + 12) * 7 + 20);
}
