#pragma once

#include <string>
#include <string_view>

#include "core/model/ResultColumn.h"

// Turns values into SQL literal text. Used only where a statement has to be produced as text (a preview, an export);
// normal queries send their values as parameters.
//
// The C# version also formats numbers and dates. That is not needed here: the driver returns those as the text the
// server wrote.
namespace spyhop::SqlLiteral {

// 'text', with the characters that are special inside a string literal escaped
std::string Quote(std::string_view text);

// 0xDEADBEEF, or '' for an empty value
std::string Binary(std::string_view bytes);

// b'101' for the value of a BIT column, given as the bytes the server sends (highest byte first)
std::string Bits(std::string_view bytes);

// True for "-12", "1.50" and "1e-7": text that can stand in SQL as a number
bool IsNumber(std::string_view text);

// The value of a result cell: NULL, a number, bytes, or 'text'
std::string Value(const CellValue& value, const ResultColumn& column);

// 'user'@'host' as used by CREATE USER and GRANT
std::string Account(std::string_view userName, std::string_view host);

// Some MySQL 8.0 versions report the text of an expression default (information_schema.COLUMNS.COLUMN_DEFAULT) escaped as
// if it were one string literal: every ' arrives as \' and every \ as \\. This turns such text back into the SQL that was
// written. Text that is not in the escaped form (MariaDB, newer MySQL) is returned as it is.
std::string UnescapeServerExpression(std::string_view text);

} // namespace spyhop::SqlLiteral
