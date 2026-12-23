// Tests of the files an export writes
#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <memory>
#include <numeric>
#include <sstream>
#include <string>

#include "core/export/ResultExporter.h"
#include "tests/core/TempFolder.h"

using namespace spyhop;
using namespace std::string_view_literals;
using ResultExporter::Format;

namespace {

std::string
Export(const ResultEdits& values, const std::vector<int>& rows, Format format, const std::string& table = "")
{
	std::ostringstream stream;
	ResultExporter::Write(stream, { values, rows, format, table });
	return stream.str();
}


// A result without edits
std::string
Export(const std::shared_ptr<ResultSet>& result, const std::vector<int>& rows, Format format, const std::string& table = "")
{
	return Export(ResultEdits(result), rows, format, table);
}


std::shared_ptr<ResultSet>
MakeResult(const std::vector<ResultColumn>& columns, const std::vector<std::vector<CellValue>>& rows)
{
	const auto result = std::make_shared<ResultSet>(columns);
	for (const std::vector<CellValue>& row : rows)
		result->AddRow(row);
	return result;
}


std::vector<int>
AllRows(int count)
{
	std::vector<int> rows(count);
	std::iota(rows.begin(), rows.end(), 0);
	return rows;
}


// A result with text columns
std::string
ExportCsv(const std::vector<std::string>& names, const std::vector<std::vector<CellValue>>& rows)
{
	std::vector<ResultColumn> columns;
	for (const std::string& name : names)
		columns.push_back({ name, "VARCHAR" });
	return Export(MakeResult(columns, rows), AllRows(static_cast<int>(rows.size())), Format::Csv);
}

} // namespace


TEST_CASE("Export: CSV")
{
	CHECK(ExportCsv({ "id", "name" }, { { "1", "a" }, { "2", "b" } }) == "id,name\r\n1,a\r\n2,b\r\n");
	CHECK(ExportCsv({ "id", "name" }, {}) == "id,name\r\n");
	CHECK(ExportCsv({ "a,b", "c" }, { { "Smith, John", "say \"hi\"" } })
		== "\"a,b\",c\r\n\"Smith, John\",\"say \"\"hi\"\"\"\r\n");
	CHECK(ExportCsv({ "x", "y" }, { { "line1\nline2", "a\r\nb" } }) == "x,y\r\n\"line1\nline2\",\"a\r\nb\"\r\n");

	// NULL is not the same as an empty text
	CHECK(ExportCsv({ "x", "y" }, { { "", std::nullopt } }) == "x,y\r\n,NULL\r\n");
}

TEST_CASE("Export: every kind of value, in the order of the rows")
{
	const auto result = MakeResult({ { "id", "BIGINT", ValueKind::Number }, { "text", "VARCHAR" },
		{ "bytes", "BLOB", ValueKind::Binary }, { "bits", "BIT", ValueKind::Bit },
		{ "time", "DATETIME", ValueKind::DateTime } }, {});
	result->AddRow({ "9007199254740993", "it's \"ü\"\n", "\x00\xff"sv, "\x05"sv, "2026-12-23 10:00:00" });
	result->AddRow({ "-0042.50", std::nullopt, ""sv, std::nullopt, std::nullopt });

	CHECK(Export(result, { 1, 0 }, Format::Csv) == "id,text,bytes,bits,time\r\n-0042.50,NULL,,NULL,NULL\r\n"
		"9007199254740993,\"it's \"\"ü\"\"\n\",0x00FF,5,2026-12-23 10:00:00\r\n");

	// All digits of a number stay, and zeros in front, which JSON does not allow, go
	CHECK(Export(result, { 0, 1 }, Format::Json) == "[\n  {\n    \"id\": 9007199254740993,\n"
		"    \"text\": \"it's \\\"ü\\\"\\n\",\n    \"bytes\": \"0x00FF\",\n    \"bits\": 5,\n"
		"    \"time\": \"2026-12-23 10:00:00\"\n  },\n  {\n    \"id\": -42.50,\n    \"text\": null,\n    \"bytes\": \"\",\n"
		"    \"bits\": null,\n    \"time\": null\n  }\n]\n");

	CHECK(Export(result, { 0, 1 }, Format::Insert, "my`table")
		== "INSERT INTO `my``table` (`id`, `text`, `bytes`, `bits`, `time`) VALUES\n"
		"  (9007199254740993, 'it\\'s \\\"ü\\\"\\n', 0x00FF, b'101', '2026-12-23 10:00:00'),\n"
		"  (-0042.50, NULL, '', NULL, NULL);\n");
}

TEST_CASE("Export: JSON is valid for text that is not UTF-8 and for no rows")
{
	const auto result = MakeResult({ { "a\"b", "VARCHAR" }, { "n", "DOUBLE", ValueKind::Number } },
		{ { "\xff\x01"sv, "1e-7" } });
	const std::string text = Export(result, { 0 }, Format::Json);
	REQUIRE(nlohmann::json::accept(text));
	CHECK(nlohmann::json::parse(text)[0]["n"] == 1e-7);
	CHECK(Export(result, {}, Format::Json) == "[]\n");
}

TEST_CASE("Export: an INSERT has 100 rows")
{
	const auto result = MakeResult({ { "id", "INT", ValueKind::Number } }, std::vector<std::vector<CellValue>>(201, { "7" }));
	const std::string text = Export(result, AllRows(201), Format::Insert, "t");
	size_t count = 0;
	for (size_t at = text.find("INSERT"); at != std::string::npos; at = text.find("INSERT", at + 1))
		count++;
	CHECK(count == 3);
	CHECK(text.ends_with("(7);\nINSERT INTO `t` (`id`) VALUES\n  (7);\n"));
	CHECK(Export(result, {}, Format::Insert, "t") == "");
}

TEST_CASE("Export: with the edits that are not applied")
{
	ResultEdits values(MakeResult({ { "id", "INT", ValueKind::Number }, { "name", "VARCHAR" } }, { { "1", "a" } }));
	EditableResult plan;
	plan.schema = "s";
	plan.table = "t";
	plan.keyIndexes = { 0 };
	plan.targetColumns = { "id", "name" };
	values.SetPlan(plan);
	CHECK_FALSE(values.SetText(0, 1, "new").has_value());
	const int added = values.AddRow();
	CHECK_FALSE(values.SetText(added, 0, "2").has_value());
	CHECK(Export(values, { 0, 1 }, Format::Csv) == "id,name\r\n1,new\r\n2,NULL\r\n");
}

TEST_CASE("Export: a file is replaced, and a failure is told")
{
	const TempFolder folder;
	const auto result = MakeResult({ { "id", "INT", ValueKind::Number } }, { { "7" } });
	const std::filesystem::path path = folder.Path() / "a.csv";
	std::ofstream(path) << "something much longer than the export";
	CHECK_FALSE(ResultExporter::WriteFile(path, { ResultEdits(result), { 0 } }).has_value());
	CHECK(std::filesystem::file_size(path) == 7);
	CHECK(ResultExporter::WriteFile(folder.Path() / "missing" / "a.csv", { ResultEdits(result), { 0 } }).has_value());
}
