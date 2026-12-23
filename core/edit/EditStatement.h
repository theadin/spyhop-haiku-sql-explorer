#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/edit/EditableResult.h"
#include "core/model/ResultColumn.h"

namespace spyhop {

// A value that travels apart from the SQL text
struct SqlParameter {
	enum class Kind {
		Text,
		Integer,	// sent as a 64 bit number: compared with text, large keys would lose digits
		Decimal,
		Binary
	};

	Kind kind = Kind::Text;
	// Empty for NULL
	std::optional<std::string> value;

	bool operator==(const SqlParameter&) const = default;
};


// A statement with its values as parameters
struct EditStatement {
	// With "?" for each parameter; this is what runs
	std::string sql;
	std::vector<SqlParameter> parameters;
	// The same with the values written into it, for the user to read
	std::string previewSql;
	// An UPDATE or DELETE by primary key must hit exactly one row
	bool expectsSingleRow = false;
};


// Turns the edits of a row into statements. The values are given by result column, as the server sends them.
namespace EditStatements {

using RowValues = std::vector<CellValue>;

// Empty cells are left out, so the server fills in defaults and automatic numbers
EditStatement Insert(const EditableResult& plan, const std::vector<ResultColumn>& columns, const RowValues& values);

// Writes only what differs. Empty when nothing does.
std::optional<EditStatement> Update(const EditableResult& plan, const std::vector<ResultColumn>& columns,
	const RowValues& original, const RowValues& current);

EditStatement Delete(const EditableResult& plan, const std::vector<ResultColumn>& columns, const RowValues& original);

// The statements as the script the user reviews
std::string PreviewScript(const std::vector<EditStatement>& statements);

// True when the user left the script as it was, apart from line breaks and blanks around it
bool IsSameScript(std::string_view first, std::string_view second);

} // namespace EditStatements


namespace CellInput {

// What typed or pasted text means in a column. Cleared text is NULL where an empty text is no value (numbers, dates, JSON).
// BIT takes a number, true, false or b'101'. When the text cannot be a value of the column, the error says why, and value
// is not set; most mistakes are left to the server, which knows the column better.
struct Parsed {
	std::optional<std::string> value;
	std::optional<std::string> error;
};
Parsed Parse(const std::string& text, const ResultColumn& column);

// The text to start editing with: the whole value, and nothing for NULL
std::string EditText(const CellValue& value, const ResultColumn& column);

} // namespace CellInput

} // namespace spyhop
