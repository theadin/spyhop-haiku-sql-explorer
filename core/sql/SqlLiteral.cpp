#include "core/sql/SqlLiteral.h"

#include "core/text/Ascii.h"

namespace spyhop::SqlLiteral {

std::string
Quote(std::string_view text)
{
	std::string quoted;
	quoted.reserve(text.size() + 2);
	quoted += '\'';
	for (const char c : text) {
		switch (c) {
			case '\0': quoted += "\\0"; break;
			case '\n': quoted += "\\n"; break;
			case '\r': quoted += "\\r"; break;
			case '\\': quoted += "\\\\"; break;
			case '\'': quoted += "\\'"; break;
			case '"': quoted += "\\\""; break;
			case '\x1a': quoted += "\\Z"; break;
			default: quoted += c; break;
		}
	}
	quoted += '\'';
	return quoted;
}


std::string
Binary(std::string_view bytes)
{
	if (bytes.empty())
		return "''";

	constexpr char kHexDigits[] = "0123456789ABCDEF";
	std::string text = "0x";
	text.reserve(2 + bytes.size() * 2);
	for (const char c : bytes) {
		const auto byte = static_cast<unsigned char>(c);
		text += kHexDigits[byte >> 4];
		text += kHexDigits[byte & 0x0f];
	}
	return text;
}


std::string
Bits(std::string_view bytes)
{
	// Write all bits, leaving out the zeros in front
	std::string digits;
	for (const char c : bytes) {
		for (int bit = 7; bit >= 0; bit--) {
			const bool isSet = (static_cast<unsigned char>(c) >> bit) & 1;
			if (isSet || !digits.empty())
				digits += isSet ? '1' : '0';
		}
	}
	return "b'" + (digits.empty() ? "0" : digits) + "'";
}


bool
IsNumber(std::string_view text)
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


std::string
Value(const CellValue& value, const ResultColumn& column)
{
	if (!value)
		return "NULL";
	if (column.kind == ValueKind::Binary)
		return Binary(*value);
	if (column.kind == ValueKind::Bit)
		return Bits(*value);
	if (column.kind == ValueKind::Number && IsNumber(*value))
		return std::string(*value);
	return Quote(*value);
}


std::string
Account(std::string_view userName, std::string_view host)
{
	return Quote(userName) + "@" + Quote(host);
}


std::string
UnescapeServerExpression(std::string_view text)
{
	// Look for the escaped form: at least one \' and no quote that is missing its backslash
	bool foundEscapedQuote = false;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '\\' && i + 1 < text.size()) {
			// A backslash and the character after it are one pair
			if (text[i + 1] == '\'')
				foundEscapedQuote = true;
			i++;
		} else if (text[i] == '\'') {
			return std::string(text);
		}
	}
	if (!foundEscapedQuote)
		return std::string(text);

	// Remove one level of escaping: \' becomes ' and \\ becomes \. Every other character is kept.
	std::string result;
	result.reserve(text.size());
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '\\' && i + 1 < text.size() && (text[i + 1] == '\'' || text[i + 1] == '\\'))
			i++;
		result += text[i];
	}
	return result;
}

} // namespace spyhop::SqlLiteral
