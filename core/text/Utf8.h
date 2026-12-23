#pragma once

#include <cstddef>
#include <string_view>

namespace spyhop::Utf8 {

// True for the second and later bytes of a character that takes more than one byte
inline bool
IsContinuationByte(char byte)
{
	return (static_cast<unsigned char>(byte) & 0xc0) == 0x80;
}


// Number of characters (code points), as opposed to bytes
inline size_t
CountCharacters(std::string_view text)
{
	size_t count = 0;
	for (const char byte : text)
		count += IsContinuationByte(byte) ? 0 : 1;
	return count;
}



// The first characters of a text. Only as much of the text is read as is returned, so a value of many megabytes costs
// nothing.
inline std::string_view
FirstCharacters(std::string_view text, size_t maxCharacters)
{
	size_t characters = 0;
	for (size_t i = 0; i < text.size(); i++) {
		if (!IsContinuationByte(text[i]) && characters++ == maxCharacters)
			return text.substr(0, i);
	}
	return text;
}

} // namespace spyhop::Utf8
