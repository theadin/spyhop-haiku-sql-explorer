#include "core/grid/GridClipboard.h"

#include <numeric>
#include <string_view>
#include <vector>

#include "core/text/Ascii.h"

namespace spyhop::GridClipboard {

namespace {

constexpr std::string_view kCsvCharactersToQuote = ",\"\r\n";


// Quotes inside a quoted field are doubled
std::string
QuoteField(const std::string& field, std::string_view charactersToQuote)
{
	if (field.find_first_of(charactersToQuote) == std::string::npos)
		return field;
	return "\"" + Ascii::ReplaceAll(field, "\"", "\"\"") + "\"";
}


// Collects fields and lines into one text. There is no line break after the last line.
class TextBuilder {
public:
	explicit TextBuilder(Format format)
		:
		fSeparator(format == Format::Csv ? "," : "\t"),
		fLineBreak(format == Format::Csv ? "\r\n" : "\n"),
		fCharactersToQuote(format == Format::Csv ? kCsvCharactersToQuote : "\t\"\r\n")
	{
	}

	void
	StartLine()
	{
		if (fHasLines)
			fText += fLineBreak;
		fHasLines = true;
		fHasFields = false;
	}

	void
	AddField(const std::string& field)
	{
		if (fHasFields)
			fText += fSeparator;
		fHasFields = true;
		fText += QuoteField(field, fCharactersToQuote);
	}

	std::string Take() { return std::move(fText); }

private:
	const std::string_view fSeparator;
	const std::string_view fLineBreak;
	const std::string_view fCharactersToQuote;
	std::string fText;
	bool fHasLines = false;
	bool fHasFields = false;
};


std::string
Build(const std::vector<int>& rows, const std::vector<int>& columns, const CellText& cellText, const ColumnName& columnName,
	bool withHeaders, Format format)
{
	TextBuilder text(format);
	if (withHeaders) {
		text.StartLine();
		for (const int column : columns)
			text.AddField(columnName(column));
	}
	for (const int row : rows) {
		text.StartLine();
		for (const int column : columns)
			text.AddField(cellText(row, column));
	}
	return text.Take();
}

} // namespace


std::string
BuildSelection(const GridSelection& selection, const CellText& cellText, const ColumnName& columnName, bool withHeaders,
	Format format)
{
	if (!selection.HasSelection())
		return {};

	const std::vector<int> rows = selection.SelectedRows();
	const std::vector<int> columns = selection.SelectedColumns();

	// A single cell is copied as it is, without any quoting
	if (rows.size() == 1 && columns.size() == 1 && !withHeaders)
		return cellText(rows[0], columns[0]);

	return Build(rows, columns,
		[&](int row, int column) { return selection.IsSelected(row, column) ? cellText(row, column) : std::string(); },
		columnName, withHeaders, format);
}


std::string
BuildTable(int rowCount, int columnCount, const CellText& cellText, const ColumnName& columnName, bool withHeaders,
	Format format)
{
	std::vector<int> rows(rowCount), columns(columnCount);
	std::iota(rows.begin(), rows.end(), 0);
	std::iota(columns.begin(), columns.end(), 0);
	return Build(rows, columns, cellText, columnName, withHeaders, format);
}


std::string
QuoteCsv(const std::string& field)
{
	return QuoteField(field, kCsvCharactersToQuote);
}

} // namespace spyhop::GridClipboard
