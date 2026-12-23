#include "core/viewer/HexDump.h"

#include <algorithm>
#include <cstdio>

namespace spyhop {

namespace {

constexpr size_t kBytesPerLine = 16;
constexpr size_t kOffsetWidth = 8;

} // namespace


HexDump
HexDump::Format(std::string_view bytes, size_t maxByteCount)
{
	static constexpr char kDigits[] = "0123456789ABCDEF";
	HexDump dump;
	dump.totalByteCount = bytes.size();
	dump.shownByteCount = std::min(bytes.size(), maxByteCount);
	const size_t lineCount = (dump.shownByteCount + kBytesPerLine - 1) / kBytesPerLine;
	dump.text.reserve(lineCount * 80);
	dump.spans.reserve(lineCount * 2);

	for (size_t start = 0; start < dump.shownByteCount; start += kBytesPerLine) {
		if (start > 0)
			dump.text += '\n';
		const std::string_view line = bytes.substr(start, std::min(kBytesPerLine, dump.shownByteCount - start));

		// Where the line starts
		char offset[24];
		std::snprintf(offset, sizeof(offset), "%08zX", start);
		dump.spans.push_back({ CodeColor::Punctuation, dump.text.size(), kOffsetWidth });
		dump.text += offset;
		dump.text += "  ";

		// The bytes as numbers, with a gap in the middle
		for (size_t i = 0; i < kBytesPerLine; i++) {
			if (i == kBytesPerLine / 2)
				dump.text += ' ';
			if (i < line.size()) {
				const unsigned char byte = line[i];
				dump.text += kDigits[byte >> 4];
				dump.text += kDigits[byte & 15];
				dump.text += ' ';
			} else {
				dump.text += "   ";
			}
		}

		// The bytes as characters
		dump.text += " |";
		dump.spans.push_back({ CodeColor::String, dump.text.size(), line.size() });
		for (const char byte : line)
			dump.text += byte >= 0x20 && byte < 0x7f ? byte : '.';
		dump.text += '|';
	}
	return dump;
}


std::string
PictureFormat(std::string_view bytes)
{
	using namespace std::string_view_literals;
	if (bytes.starts_with("\x89PNG\r\n\x1a\n"sv))
		return "PNG";
	if (bytes.starts_with("\xff\xd8\xff"sv) && bytes.size() >= 4)
		return "JPEG";
	if (bytes.starts_with("GIF8"sv))
		return "GIF";
	if (bytes.starts_with("BM"sv) && bytes.size() >= 26)
		return "BMP";
	if (bytes.starts_with("RIFF"sv) && bytes.size() >= 12 && bytes.substr(8, 4) == "WEBP"sv)
		return "WebP";
	if (bytes.starts_with("\0\0\1\0"sv) && bytes.size() >= 22)
		return "ICO";
	return "";
}

} // namespace spyhop
