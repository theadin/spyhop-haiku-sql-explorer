#pragma once

#include <cstddef>
#include <string>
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


// Adds a character by its number
inline void
Append(std::string& text, unsigned codePoint)
{
	if (codePoint < 0x80) {
		text += static_cast<char>(codePoint);
		return;
	}

	// The first byte says how many follow, with six bits each
	const int followingCount = codePoint < 0x800 ? 1 : codePoint < 0x10000 ? 2 : 3;
	const unsigned mark = followingCount == 1 ? 0xc0 : followingCount == 2 ? 0xe0 : 0xf0;
	text += static_cast<char>(mark | (codePoint >> (6 * followingCount)));
	for (int i = followingCount - 1; i >= 0; i--)
		text += static_cast<char>(0x80 | ((codePoint >> (6 * i)) & 0x3f));
}


// Reads the character at a position and moves behind it. -1 when the bytes there are not UTF-8.
inline int
ReadCharacter(std::string_view text, size_t& position)
{
	const unsigned first = static_cast<unsigned char>(text[position]);
	if (first < 0x80) {
		position++;
		return static_cast<int>(first);
	}
	const int followingCount = first >= 0xc2 && first < 0xe0 ? 1 : first >= 0xe0 && first < 0xf0 ? 2
		: first >= 0xf0 && first < 0xf5 ? 3 : 0;
	if (followingCount == 0 || position + followingCount >= text.size())
		return -1;
	int codePoint = static_cast<int>(first & (0x3f >> followingCount));
	for (int i = 1; i <= followingCount; i++) {
		if (!IsContinuationByte(text[position + i]))
			return -1;
		codePoint = (codePoint << 6) | (text[position + i] & 0x3f);
	}

	// Numbers written with more bytes than needed, and halves of UTF-16 pairs, are not allowed
	const int smallest = followingCount == 1 ? 0x80 : followingCount == 2 ? 0x800 : 0x10000;
	if (codePoint < smallest || codePoint > 0x10ffff || (codePoint >= 0xd800 && codePoint < 0xe000))
		return -1;
	position += followingCount + 1;
	return codePoint;
}


inline bool
IsValid(std::string_view text)
{
	size_t position = 0;
	while (position < text.size()) {
		if (ReadCharacter(text, position) < 0)
			return false;
	}
	return true;
}

} // namespace spyhop::Utf8

