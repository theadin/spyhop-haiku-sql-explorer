#include "core/text/NumberText.h"

#include <algorithm>
#include <charconv>

namespace spyhop::NumberText {

namespace {

// Puts a comma between every three digits in front of the decimal point
std::string
InsertThousands(std::string text)
{
	for (size_t position = std::min(text.find('.'), text.size()); position > 3;) {
		position -= 3;
		text.insert(position, ",");
	}
	return text;
}

} // namespace


std::string
WithThousands(uint64_t number)
{
	return InsertThousands(std::to_string(number));
}


std::string
Fixed(double number, int decimals)
{
	// Large enough for every double
	char buffer[400];
	const auto result = std::to_chars(buffer, buffer + sizeof(buffer), number, std::chars_format::fixed, decimals);
	return InsertThousands(std::string(buffer, result.ptr));
}

} // namespace spyhop::NumberText
