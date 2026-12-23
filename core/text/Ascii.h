#pragma once

#include <algorithm>
#include <string>
#include <string_view>

// Small text helpers that look at ASCII characters only.
//
// All text in the core is UTF-8 and all offsets are byte offsets, the same as in the Scintilla editor. The bytes of a
// character outside ASCII are all 128 or higher, so these helpers never cut such a character or change it, and unlike
// the <cctype> functions they do not depend on the user's locale.
namespace spyhop::Ascii {

inline bool
IsSpace(char character)
{
	return character == ' ' || (character >= '\t' && character <= '\r');
}


inline bool
IsControl(char character)
{
	return (character >= 0 && character < ' ') || character == 0x7f;
}


inline bool
IsDigit(char character)
{
	return character >= '0' && character <= '9';
}


inline bool
IsLetter(char character)
{
	return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
}


// True for a character that can be part of an unquoted SQL name or keyword. Every byte of a character outside ASCII
// counts, so names such as "größe" stay in one piece.
inline bool
IsWordCharacter(char character)
{
	return IsLetter(character) || IsDigit(character) || character == '_' || character == '$'
		|| static_cast<unsigned char>(character) > 127;
}


inline char
ToLower(char character)
{
	return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a') : character;
}


inline char
ToUpper(char character)
{
	return character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character;
}


inline std::string
ToUpper(std::string_view text)
{
	std::string upper(text);
	for (char& character : upper)
		character = ToUpper(character);
	return upper;
}


inline std::string
ToLower(std::string_view text)
{
	std::string lower(text);
	for (char& character : lower)
		character = ToLower(character);
	return lower;
}


inline bool
EqualsIgnoreCase(std::string_view left, std::string_view right)
{
	return left.size() == right.size() && std::equal(left.begin(), left.end(), right.begin(),
		[](char a, char b) { return ToLower(a) == ToLower(b); });
}


inline bool
StartsWithIgnoreCase(std::string_view text, std::string_view prefix)
{
	return text.size() >= prefix.size() && EqualsIgnoreCase(text.substr(0, prefix.size()), prefix);
}


// Orders text without regard to upper and lower case, for sorted lists and as the order of a std::map or std::set
struct LessIgnoreCase {
	using is_transparent = void;

	bool
	operator()(std::string_view left, std::string_view right) const
	{
		return std::lexicographical_compare(left.begin(), left.end(), right.begin(), right.end(), [](char a, char b) {
			return static_cast<unsigned char>(ToUpper(a)) < static_cast<unsigned char>(ToUpper(b));
		});
	}
};


// Offset of the first occurrence, or std::string_view::npos
inline size_t
FindIgnoreCase(std::string_view text, std::string_view wanted, size_t from = 0)
{
	if (from > text.size())
		return std::string_view::npos;
	const auto found = std::search(text.begin() + from, text.end(), wanted.begin(), wanted.end(),
		[](char a, char b) { return ToLower(a) == ToLower(b); });
	return found == text.end() && !wanted.empty() ? std::string_view::npos : found - text.begin();
}


inline bool
ContainsIgnoreCase(std::string_view text, std::string_view wanted)
{
	return FindIgnoreCase(text, wanted) != std::string_view::npos;
}


// The text without the whitespace at both ends
inline std::string_view
Trim(std::string_view text)
{
	while (!text.empty() && IsSpace(text.front()))
		text.remove_prefix(1);
	while (!text.empty() && IsSpace(text.back()))
		text.remove_suffix(1);
	return text;
}


// The text with every occurrence of "from" replaced by "to"
inline std::string
ReplaceAll(std::string_view text, std::string_view from, std::string_view to)
{
	std::string result;
	size_t position = 0;
	while (true) {
		const size_t found = text.find(from, position);
		if (found == std::string_view::npos || from.empty())
			return result.append(text.substr(position));
		result.append(text.substr(position, found - position)).append(to);
		position = found + from.size();
	}
}

} // namespace spyhop::Ascii
