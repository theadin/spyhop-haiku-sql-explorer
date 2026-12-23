#include "core/text/ByteSize.h"

#include <cmath>
#include <iterator>

#include "core/text/NumberText.h"

namespace spyhop::ByteSize {

std::string
Format(uint64_t bytes)
{
	// Below 1 KB the exact count is all there is to say
	const std::string exact = NumberText::WithThousands(bytes);
	if (bytes < 1024)
		return exact + (bytes == 1 ? " byte" : " bytes");
	return FormatShort(bytes) + " (" + exact + " bytes)";
}


std::string
FormatShort(uint64_t bytes)
{
	static constexpr const char* kUnits[] = { "B", "KB", "MB", "GB", "TB", "PB" };

	// Divide down to the largest unit that keeps the number under 1024 after rounding to one decimal, so 1,048,575 bytes
	// reads "1 MB" and not "1024 KB"
	const auto rounded = [](double size) { return std::round(size * 10) / 10; };
	double size = static_cast<double>(bytes);
	size_t unit = 0;
	while (rounded(size) >= 1024 && unit + 1 < std::size(kUnits)) {
		size /= 1024;
		unit++;
	}

	// The decimal is left out when it is zero
	std::string text = NumberText::Fixed(rounded(size), 1);
	if (text.ends_with(".0"))
		text.resize(text.size() - 2);
	return text + " " + kUnits[unit];
}

} // namespace spyhop::ByteSize
