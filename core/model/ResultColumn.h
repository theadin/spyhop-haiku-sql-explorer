#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace spyhop {

// What the values of a result column are. The driver returns every value as text written by the server, so this decides
// how the text is shown and sorted.
enum class ValueKind {
	Text,			// also JSON, ENUM and SET
	Number,			// integers, DECIMAL, FLOAT, DOUBLE, YEAR
	DateTime,		// DATE, DATETIME, TIMESTAMP: their text sorts in time order
	Time,			// can be negative and longer than a day: "-838:59:59"
	Bit,			// raw bytes, the highest first
	Binary			// BLOB, BINARY, GEOMETRY: raw bytes
};

struct ResultColumn {
	// Column label as returned by the server
	std::string name;
	// Server type name such as "VARCHAR" or "DATETIME"
	std::string typeName;
	ValueKind kind = ValueKind::Text;
};

// One value of a result; empty is NULL
using CellValue = std::optional<std::string_view>;

} // namespace spyhop
