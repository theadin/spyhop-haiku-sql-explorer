#include "core/db/FieldDescription.h"

#include <string_view>

#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// The character set number of columns that hold bytes instead of text
constexpr unsigned int kBinaryCharacterSet = 63;

// Bytes per character in the connection's character set (utf8mb4). The server multiplies the length of text columns by it.
constexpr unsigned long kBytesPerCharacter = 4;


// "TINY", "", "MEDIUM" or "LONG". All sizes of BLOB and TEXT arrive as the same type and differ in their length only.
std::string
SizePrefix(unsigned long length, bool isBinary)
{
	const unsigned long factor = isBinary ? 1 : kBytesPerCharacter;
	if (length <= 255 * factor)
		return "TINY";
	if (length <= 65535 * factor)
		return "";
	return length <= 16777215 * factor ? "MEDIUM" : "LONG";
}


std::string
IntegerName(const char* name, const MYSQL_FIELD& field)
{
	return (field.flags & UNSIGNED_FLAG) != 0 ? std::string(name) + " UNSIGNED" : name;
}


// MariaDB sends a more exact name for types that travel as text or bytes, such as "uuid", "inet6", "json" or "point".
// Empty when there is none, and always on MySQL.
std::string
ExtendedTypeName(const MYSQL_FIELD& field)
{
	for (const mariadb_field_attr_t attribute : { MARIADB_FIELD_ATTR_DATA_TYPE_NAME, MARIADB_FIELD_ATTR_FORMAT_NAME }) {
		MARIADB_CONST_STRING name{};
		if (mariadb_field_attr(&name, &field, attribute) == 0 && name.str != nullptr && name.length > 0)
			return Ascii::ToUpper(std::string_view(name.str, name.length));
	}
	return {};
}


ResultColumn
DescribeType(const MYSQL_FIELD& field)
{
	const bool isBinary = field.charsetnr == kBinaryCharacterSet;
	const ValueKind textOrBinary = isBinary ? ValueKind::Binary : ValueKind::Text;

	switch (field.type) {
		// Numbers
		case MYSQL_TYPE_TINY:
			return { "", IntegerName("TINYINT", field), ValueKind::Number };
		case MYSQL_TYPE_SHORT:
			return { "", IntegerName("SMALLINT", field), ValueKind::Number };
		case MYSQL_TYPE_INT24:
			return { "", IntegerName("MEDIUMINT", field), ValueKind::Number };
		case MYSQL_TYPE_LONG:
			return { "", IntegerName("INT", field), ValueKind::Number };
		case MYSQL_TYPE_LONGLONG:
			return { "", IntegerName("BIGINT", field), ValueKind::Number };
		case MYSQL_TYPE_DECIMAL:
		case MYSQL_TYPE_NEWDECIMAL:
			return { "", "DECIMAL", ValueKind::Number };
		case MYSQL_TYPE_FLOAT:
			return { "", "FLOAT", ValueKind::Number };
		case MYSQL_TYPE_DOUBLE:
			return { "", "DOUBLE", ValueKind::Number };
		case MYSQL_TYPE_YEAR:
			return { "", "YEAR", ValueKind::Number };
		case MYSQL_TYPE_BIT:
			return { "", "BIT", ValueKind::Bit };

		// Dates and times
		case MYSQL_TYPE_DATE:
		case MYSQL_TYPE_NEWDATE:
			return { "", "DATE", ValueKind::DateTime };
		case MYSQL_TYPE_DATETIME:
		case MYSQL_TYPE_DATETIME2:
			return { "", "DATETIME", ValueKind::DateTime };
		case MYSQL_TYPE_TIMESTAMP:
		case MYSQL_TYPE_TIMESTAMP2:
			return { "", "TIMESTAMP", ValueKind::DateTime };
		case MYSQL_TYPE_TIME:
		case MYSQL_TYPE_TIME2:
			return { "", "TIME", ValueKind::Time };

		// Text and bytes. JSON is text although MySQL marks it as binary.
		case MYSQL_TYPE_JSON:
			return { "", "JSON", ValueKind::Text };
		case MYSQL_TYPE_GEOMETRY:
			return { "", "GEOMETRY", ValueKind::Binary };
		case MYSQL_TYPE_ENUM:
			return { "", "ENUM", ValueKind::Text };
		case MYSQL_TYPE_SET:
			return { "", "SET", ValueKind::Text };
		case MYSQL_TYPE_VARCHAR:
		case MYSQL_TYPE_VAR_STRING:
			return { "", isBinary ? "VARBINARY" : "VARCHAR", textOrBinary };
		case MYSQL_TYPE_STRING:
			// Both servers send ENUM and SET columns as CHAR with a flag
			if ((field.flags & ENUM_FLAG) != 0)
				return { "", "ENUM", ValueKind::Text };
			if ((field.flags & SET_FLAG) != 0)
				return { "", "SET", ValueKind::Text };
			return { "", isBinary ? "BINARY" : "CHAR", textOrBinary };
		case MYSQL_TYPE_TINY_BLOB:
		case MYSQL_TYPE_MEDIUM_BLOB:
		case MYSQL_TYPE_LONG_BLOB:
		case MYSQL_TYPE_BLOB:
			return { "", SizePrefix(field.length, isBinary) + (isBinary ? "BLOB" : "TEXT"), textOrBinary };

		// "SELECT NULL"
		case MYSQL_TYPE_NULL:
			return { "", "NULL", ValueKind::Text };
		default:
			break;
	}

	// A type that is newer than the driver
	return { "", "", textOrBinary };
}

} // namespace


ResultColumn
DescribeField(const MYSQL_FIELD& field)
{
	ResultColumn column = DescribeType(field);
	column.name.assign(field.name, field.name_length);
	if (const std::string extendedName = ExtendedTypeName(field); !extendedName.empty())
		column.typeName = extendedName;
	return column;
}

} // namespace spyhop
