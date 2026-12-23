#include "core/viewer/CsvText.h"

#include <algorithm>

#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// How far the quick check looks for the end of the first line
constexpr size_t kQuickCheckLength = 64 * 1024;


bool
IsLineBreak(char character)
{
	return character == '\r' || character == '\n';
}


// Reads a field at a position and moves behind it. False when the quoting is wrong.
bool
ReadField(std::string_view text, char separator, size_t& index, std::string& field)
{
	const auto isFieldEnd = [&] { return index >= text.size() || text[index] == separator || IsLineBreak(text[index]); };
	if (index >= text.size() || text[index] != '"') {
		while (!isFieldEnd()) {
			if (text[index] == '"')
				return false;
			field += text[index++];
		}
		return true;
	}

	// In quotes, where a doubled quote is one quote
	index++;
	while (index < text.size()) {
		if (text[index] != '"') {
			field += text[index++];
		} else if (text.substr(index + 1, 1) == "\"") {
			field += '"';
			index += 2;
		} else {
			index++;
			return isFieldEnd();
		}
	}
	return false;
}


// The lines of the text with one separator, or nothing when it is no CSV with that separator
std::vector<std::vector<std::string>>
ParseWith(std::string_view text, char separator)
{
	std::vector<std::vector<std::string>> rows;
	std::vector<std::string> fields;
	size_t index = 0;
	while (true) {
		std::string field;
		if (!ReadField(text, separator, index, field))
			return {};
		fields.push_back(std::move(field));
		if (index < text.size() && text[index] == separator) {
			index++;
			continue;
		}

		// The end of the line
		if (index < text.size())
			index += text.substr(index, 2) == "\r\n" ? 2 : 1;
		if (fields.size() == 1 && Ascii::Trim(fields[0]).empty()) {
			// Blank lines are only allowed at the end
			if (!Ascii::Trim(text.substr(index)).empty())
				return {};
			break;
		}
		if (fields.size() < 2 || (!rows.empty() && fields.size() != rows[0].size()))
			return {};
		rows.push_back(std::move(fields));
		fields.clear();
		if (index >= text.size())
			break;
	}
	return rows.size() >= 2 ? rows : std::vector<std::vector<std::string>>();
}

} // namespace


bool
CsvTable::MightBeCsv(std::string_view text)
{
	const size_t lineEnd = text.substr(0, kQuickCheckLength).find_first_of("\r\n");
	return lineEnd != std::string_view::npos && lineEnd > 0
		&& text.substr(0, lineEnd).find_first_of(",;\t") != std::string_view::npos
		&& std::any_of(text.begin() + lineEnd, text.end(), [](char character) { return !Ascii::IsSpace(character); });
}


std::optional<CsvTable>
CsvTable::Parse(std::string_view text)
{
	std::optional<CsvTable> table;
	if (!MightBeCsv(text))
		return table;
	for (const char separator : { ',', ';', '\t' }) {
		std::vector<std::vector<std::string>> rows = ParseWith(text, separator);
		if (!rows.empty() && (!table || rows[0].size() > table->rows[0].size()))
			table = CsvTable{ separator, std::move(rows) };
	}
	return table;
}


std::string
CsvTable::SeparatorName() const
{
	return separator == ';' ? "semicolon" : separator == '\t' ? "tab" : "comma";
}


std::shared_ptr<ResultSet>
CsvTable::ToResultSet(bool isFirstLineHeader) const
{
	std::vector<ResultColumn> columns;
	for (size_t i = 0; i < rows[0].size(); i++) {
		const std::string title(isFirstLineHeader ? Ascii::Trim(rows[0][i]) : std::string_view());
		columns.push_back({ title.empty() ? "Column " + std::to_string(i + 1) : title, "", ValueKind::Text });
	}
	const auto result = std::make_shared<ResultSet>(std::move(columns));
	for (size_t row = isFirstLineHeader ? 1 : 0; row < rows.size(); row++)
		result->AddRow(std::vector<CellValue>(rows[row].begin(), rows[row].end()));
	return result;
}

} // namespace spyhop
