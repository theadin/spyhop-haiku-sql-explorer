#include "core/export/ResultExporter.h"

#include <cerrno>
#include <cstring>
#include <fstream>

#include <nlohmann/json.hpp>

#include "core/grid/GridCellText.h"
#include "core/grid/GridClipboard.h"
#include "core/sql/SqlIdentifier.h"
#include "core/sql/SqlLiteral.h"

namespace spyhop::ResultExporter {

namespace {

constexpr int kRowsPerInsert = 100;


// The text of a value that is not NULL. Bytes are written as 0x..., because CSV and JSON hold only text.
std::string
TextOf(const CellValue& value, const ResultColumn& column)
{
	if (column.kind == ValueKind::Binary)
		return value->empty() ? std::string() : SqlLiteral::Binary(*value);
	return GridCellText::ClipboardText(value, column);
}


// A text in quotes. Bytes that are not UTF-8 become a replacement character.
std::string
JsonQuote(const std::string& text)
{
	return nlohmann::json(text).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}


// Numbers stay as the server wrote them, so no digit is lost. JSON allows no zeros in front (ZEROFILL).
std::string
JsonValue(const CellValue& value, const ResultColumn& column)
{
	if (!value)
		return "null";
	std::string text = TextOf(value, column);
	if (column.kind != ValueKind::Number && column.kind != ValueKind::Bit)
		return JsonQuote(text);
	const size_t firstDigit = text.starts_with('-') ? 1 : 0;
	size_t zeroCount = 0;
	while (firstDigit + zeroCount + 1 < text.size() && text[firstDigit + zeroCount] == '0'
		&& text[firstDigit + zeroCount + 1] >= '0' && text[firstDigit + zeroCount + 1] <= '9') {
		zeroCount++;
	}
	text.erase(firstDigit, zeroCount);
	return nlohmann::json::accept(text) ? text : JsonQuote(text);
}


void
WriteCsv(std::ostream& stream, const Job& job)
{
	const std::vector<ResultColumn>& columns = job.values.Columns();
	for (size_t i = 0; i < columns.size(); i++)
		stream << (i > 0 ? "," : "") << GridClipboard::QuoteCsv(columns[i].name);
	stream << "\r\n";
	for (const int row : job.rows) {
		if (!stream)
			return;
		for (size_t i = 0; i < columns.size(); i++) {
			const CellValue value = job.values.Cell(row, static_cast<int>(i));
			stream << (i > 0 ? "," : "") << (value ? GridClipboard::QuoteCsv(TextOf(value, columns[i])) : "NULL");
		}
		stream << "\r\n";
	}
}


void
WriteJson(std::ostream& stream, const Job& job)
{
	const std::vector<ResultColumn>& columns = job.values.Columns();
	std::vector<std::string> names;
	for (const ResultColumn& column : columns)
		names.push_back(JsonQuote(column.name));
	stream << "[";
	const char* rowSeparator = "\n";
	for (const int row : job.rows) {
		if (!stream)
			return;
		stream << rowSeparator << "  {";
		for (size_t i = 0; i < columns.size(); i++) {
			stream << (i > 0 ? ",\n    " : "\n    ") << names[i] << ": "
				<< JsonValue(job.values.Cell(row, static_cast<int>(i)), columns[i]);
		}
		stream << "\n  }";
		rowSeparator = ",\n";
	}
	stream << (job.rows.empty() ? "]\n" : "\n]\n");
}


void
WriteInserts(std::ostream& stream, const Job& job)
{
	const std::vector<ResultColumn>& columns = job.values.Columns();
	std::vector<std::string> names;
	for (const ResultColumn& column : columns)
		names.push_back(column.name);
	const std::string start
		= "INSERT INTO " + SqlIdentifier::Quote(job.table) + " (" + SqlIdentifier::QuoteList(names) + ") VALUES\n";
	for (size_t number = 0; number < job.rows.size(); number++) {
		if (!stream)
			return;
		stream << (number % kRowsPerInsert == 0 ? start : "") << "  (";
		for (size_t i = 0; i < columns.size(); i++) {
			stream << (i > 0 ? ", " : "")
				<< SqlLiteral::Value(job.values.Cell(job.rows[number], static_cast<int>(i)), columns[i]);
		}
		const bool isLast = number + 1 == job.rows.size() || (number + 1) % kRowsPerInsert == 0;
		stream << (isLast ? ");\n" : "),\n");
	}
}

} // namespace


void
Write(std::ostream& stream, const Job& job)
{
	switch (job.format) {
		case Format::Csv:
			WriteCsv(stream, job);
			break;
		case Format::Json:
			WriteJson(stream, job);
			break;
		case Format::Insert:
			WriteInserts(stream, job);
			break;
	}
}


std::optional<std::string>
WriteFile(const std::filesystem::path& path, const Job& job)
{
	errno = 0;
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	if (file)
		Write(file, job);
	file.close();
	if (file)
		return std::nullopt;
	return errno != 0 ? std::strerror(errno) : "the file could not be written";
}

} // namespace spyhop::ResultExporter
