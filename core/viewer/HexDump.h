#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/viewer/CodeColor.h"

namespace spyhop {

// Bytes for reading, 16 on a line: "00000000  48 65 6C 6C 6F 20 77 6F  72 6C 64 0A 00 01 02 03  |Hello world.....|"
struct HexDump {
	// 1 MB of bytes makes about 5 MB of text
	static constexpr size_t kMaxByteCount = 1024 * 1024;

	std::string text;
	std::vector<ColorSpan> spans;
	size_t shownByteCount = 0;
	size_t totalByteCount = 0;

	bool IsCut() const { return shownByteCount < totalByteCount; }

	static HexDump Format(std::string_view bytes, size_t maxByteCount = kMaxByteCount);
};


// "PNG", "JPEG", "GIF", "BMP", "WebP" or "ICO" when the bytes start like such a picture, otherwise empty
std::string PictureFormat(std::string_view bytes);

} // namespace spyhop
