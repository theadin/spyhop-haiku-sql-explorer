#include "core/edit/EditStatement.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <stdexcept>

#include "core/grid/GridCellText.h"
#include "core/sql/SqlIdentifier.h"
#include "core/sql/SqlLiteral.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// True for "-12", "1.50" and "1e-7": text that can stand in SQL as a number
bool
IsNumberLiteral(std::string_view text)
{
	const auto skipDigits = [&] {
		size_t count = 0;
		while (count < text.size() && Ascii::IsDigit(text[count]))
			count++;
		text.remove_prefix(count);
		return count;
	};
	if (text.starts_with('-') || text.starts_with('+'))
		text.remove_prefix(1);
	size_t digitCount = skipDigits();
	if (text.starts_with('.')) {
		text.remove_prefix(1);
		digitCount += skipDigits();
	}
	if (digitCount == 0)
		return false;
	if (text.starts_with('e') || text.starts_with('E')) {
		text.remove_prefix(1);
		if (text.starts_with('-') || text.starts_with('+'))
			text.remove_prefix(1);
		if (skipDigits() == 0)
			return false;
	}
	return text.empty();
}


// True when the text is a whole number of at most 64 bits
bool
IsInteger64(std::string_view text)
{
	const char* end = text.data() + text.size();
	if (text.starts_with('-')) {
		int64_t number = 0;
		const auto result = std::from_chars(text.data(), end, number);
		return result.ec == std::errc() && result.ptr == end;
	}
	uint64_t number = 0;
	const auto result = std::from_chars(text.data(), end, number);
	return result.ec == std::errc() && result.ptr == end;
}


SqlParameter
ToParameter(const CellValue& value, const ResultColumn& column)
{
	if (!value)
		return {};
	switch (column.kind) {
		case ValueKind::Binary:
			return { SqlParameter::Kind::Binary, std::string(*value) };
		case ValueKind::Bit:
			// As text, '1' would be the byte 0x31
			return { SqlParameter::Kind::Integer, GridCellText::ClipboardText(value, column) };
		case ValueKind::Number:
			if (column.typeName == "DECIMAL" && IsNumberLiteral(*value))
				return { SqlParameter::Kind::Decimal, std::string(*value) };
			if (IsInteger64(*value))
				return { SqlParameter::Kind::Integer, std::string(*value) };
			break;
		default:
			break;
	}
	return { SqlParameter::Kind::Text, std::string(*value) };
}


std::string
ToLiteral(const CellValue& value, const ResultColumn& column)
{
	if (!value)
		return "NULL";
	if (column.kind == ValueKind::Binary)
		return SqlLiteral::Binary(*value);
	if (column.kind == ValueKind::Bit)
		return SqlLiteral::Bits(*value);
	if (column.kind == ValueKind::Number && IsNumberLiteral(*value))
		return std::string(*value);
	return SqlLiteral::Quote(*value);
}


bool
IsSameValue(const CellValue& left, const CellValue& right, const ResultColumn& column)
{
	// The bytes of a BIT can have zeros in front
	if (left && right && column.kind == ValueKind::Bit)
		return GridCellText::ClipboardText(left, column) == GridCellText::ClipboardText(right, column);
	return left == right;
}


// Adds " WHERE `key` = ? AND … LIMIT 1", with the values the row had when it was read
void
AddWhere(EditStatement& statement, const EditableResult& plan, const std::vector<ResultColumn>& columns,
	const EditStatements::RowValues& original)
{
	if (plan.keyIndexes.empty())
		throw std::logic_error("The table has no primary key, so its rows cannot be edited safely.");
	std::string separator = " WHERE ";
	for (const int index : plan.keyIndexes) {
		if (!plan.targetColumns[index])
			throw std::logic_error("A primary key column does not belong to a table column.");
		const std::string name = SqlIdentifier::Quote(*plan.targetColumns[index]);
		statement.sql += separator + name + " = ?";
		statement.previewSql += separator + name + " = " + ToLiteral(original[index], columns[index]);
		statement.parameters.push_back(ToParameter(original[index], columns[index]));
		separator = " AND ";
	}
	statement.sql += " LIMIT 1";
	statement.previewSql += " LIMIT 1";
	statement.expectsSingleRow = true;
}


std::string
NormalizeScript(std::string_view script)
{
	const std::string text = Ascii::ReplaceAll(Ascii::ReplaceAll(script, "\r\n", "\n"), "\r", "\n");
	return std::string(Ascii::Trim(text));
}

} // namespace


namespace EditStatements {

EditStatement
Insert(const EditableResult& plan, const std::vector<ResultColumn>& columns, const RowValues& values)
{
	EditStatement statement;
	std::string names, places, literals;
	for (size_t i = 0; i < columns.size(); i++) {
		if (!values[i] || !plan.targetColumns[i])
			continue;
		const std::string separator = names.empty() ? "" : ", ";
		names += separator + SqlIdentifier::Quote(*plan.targetColumns[i]);
		places += separator + "?";
		literals += separator + ToLiteral(values[i], columns[i]);
		statement.parameters.push_back(ToParameter(values[i], columns[i]));
	}
	const std::string start = "INSERT INTO " + SqlIdentifier::Qualified(plan.schema, plan.table) + " (" + names + ") VALUES (";
	statement.sql = start + places + ")";
	statement.previewSql = start + literals + ")";
	return statement;
}


std::optional<EditStatement>
Update(const EditableResult& plan, const std::vector<ResultColumn>& columns, const RowValues& original,
	const RowValues& current)
{
	EditStatement statement;
	statement.sql = "UPDATE " + SqlIdentifier::Qualified(plan.schema, plan.table);
	statement.previewSql = statement.sql;
	std::string separator = " SET ";
	for (size_t i = 0; i < columns.size(); i++) {
		if (!plan.targetColumns[i] || IsSameValue(original[i], current[i], columns[i]))
			continue;
		const std::string name = SqlIdentifier::Quote(*plan.targetColumns[i]);
		statement.sql += separator + name + " = ?";
		statement.previewSql += separator + name + " = " + ToLiteral(current[i], columns[i]);
		statement.parameters.push_back(ToParameter(current[i], columns[i]));
		separator = ", ";
	}
	if (statement.parameters.empty())
		return std::nullopt;
	AddWhere(statement, plan, columns, original);
	return statement;
}


EditStatement
Delete(const EditableResult& plan, const std::vector<ResultColumn>& columns, const RowValues& original)
{
	EditStatement statement;
	statement.sql = "DELETE FROM " + SqlIdentifier::Qualified(plan.schema, plan.table);
	statement.previewSql = statement.sql;
	AddWhere(statement, plan, columns, original);
	return statement;
}


std::string
PreviewScript(const std::vector<EditStatement>& statements)
{
	std::string script;
	for (const EditStatement& statement : statements)
		script += statement.previewSql + ";\n";
	return script;
}


bool
IsSameScript(std::string_view first, std::string_view second)
{
	return NormalizeScript(first) == NormalizeScript(second);
}

} // namespace EditStatements


namespace CellInput {

Parsed
Parse(const std::string& text, const ResultColumn& column)
{
	// An empty text is a value only in the text types. MariaDB reports these other types as text too.
	if (text.empty()) {
		const std::initializer_list<std::string_view> typesWithoutEmptyText = { "JSON", "UUID", "INET4", "INET6", "NULL" };
		const bool holdsEmptyText = column.kind == ValueKind::Text
			&& std::none_of(typesWithoutEmptyText.begin(), typesWithoutEmptyText.end(),
				[&](std::string_view type) { return Ascii::EqualsIgnoreCase(column.typeName, type); });
		return { holdsEmptyText ? std::optional<std::string>("") : std::nullopt, std::nullopt };
	}
	if (column.kind != ValueKind::Bit)
		return { text, std::nullopt };

	// BIT: a word, binary digits or a decimal number
	const std::string word = Ascii::ToLower(Ascii::Trim(text));
	std::string_view digits = word;
	int base = 10;
	if (word == "true" || word == "false") {
		digits = word == "true" ? "1" : "0";
	} else if (word.starts_with("0b")) {
		digits.remove_prefix(2);
		base = 2;
	} else if (word.size() > 3 && word.starts_with("b'") && word.ends_with('\'')) {
		digits = digits.substr(2, word.size() - 3);
		base = 2;
	}
	uint64_t number = 0;
	const auto result = std::from_chars(digits.data(), digits.data() + digits.size(), number, base);
	if (digits.empty() || result.ec != std::errc() || result.ptr != digits.data() + digits.size())
		return { std::nullopt, "\"" + text + "\" is no value for a BIT column. Type a number, true, false or b'101'." };

	// The same form in which the server sends it: bytes, the highest first
	std::string bytes;
	do {
		bytes.insert(bytes.begin(), static_cast<char>(number & 0xff));
		number >>= 8;
	} while (number != 0);
	return { bytes, std::nullopt };
}


std::string
EditText(const CellValue& value, const ResultColumn& column)
{
	return GridCellText::ClipboardText(value, column);
}

} // namespace CellInput

} // namespace spyhop
