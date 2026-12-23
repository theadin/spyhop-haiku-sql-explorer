#include "core/viewer/JsonText.h"

#include <algorithm>

#include "core/text/Ascii.h"
#include "core/text/Utf8.h"

namespace spyhop::JsonText {

namespace {

// Reads JSON strictly (no comments, no comma at the end) and writes it again with line breaks and indentation. It keeps
// its own list of open brackets instead of calling itself, so deeply nested text cannot use up the stack.
class Formatter {
public:
	explicit Formatter(std::string_view text) : fText(text) {}

	// False when the text is not valid. Position() is then where it stops being JSON.
	bool Run()
	{
		if (!ReadValue())
			return false;
		while (!fOpen.empty()) {
			if (IsTooDeep() || !ReadNextInBracket())
				return false;
		}
		SkipBlanks();
		return fPosition == fText.size();
	}

	bool IsTooDeep() const { return fOpen.size() > FormattedText::kMaxDepth; }
	size_t Position() const { return fPosition; }
	std::string& Output() { return fOutput; }

private:
	char Peek() const { return fPosition < fText.size() ? fText[fPosition] : '\0'; }

	void SkipBlanks()
	{
		while (Peek() == ' ' || Peek() == '\t' || Peek() == '\r' || Peek() == '\n')
			fPosition++;
	}

	void StartLine()
	{
		fOutput += '\n';
		fOutput.append(fOpen.size() * 2, ' ');
	}

	// A value; an object or array is only opened
	bool ReadValue()
	{
		SkipBlanks();
		const char first = Peek();
		if (first == '{' || first == '[') {
			fPosition++;
			fOutput += first;
			fOpen.push_back(first);
			fIsFirst = true;
			return true;
		}
		if (first == '"')
			return ReadString();
		if (first == '-' || Ascii::IsDigit(first))
			return ReadNumber();
		for (const std::string_view word : { "true", "false", "null" }) {
			if (fText.substr(fPosition, word.size()) == word) {
				fPosition += word.size();
				fOutput += word;
				return true;
			}
		}
		return false;
	}

	// The next entry of the innermost object or array, or its end
	bool ReadNextInBracket()
	{
		const bool isObject = fOpen.back() == '{';
		const bool wasFirst = fIsFirst;
		fIsFirst = false;
		SkipBlanks();
		if (Peek() == (isObject ? '}' : ']')) {
			fPosition++;
			fOpen.pop_back();
			if (!wasFirst)
				StartLine();
			fOutput += isObject ? '}' : ']';
			return true;
		}
		if (!wasFirst) {
			if (Peek() != ',')
				return false;
			fPosition++;
			fOutput += ',';
			SkipBlanks();
		}
		StartLine();
		if (isObject) {
			if (Peek() != '"' || !ReadString())
				return false;
			SkipBlanks();
			if (Peek() != ':')
				return false;
			fPosition++;
			fOutput += ": ";
		}
		return ReadValue();
	}

	bool ReadNumber()
	{
		const size_t start = fPosition;
		const auto readDigits = [this] {
			const size_t first = fPosition;
			while (Ascii::IsDigit(Peek()))
				fPosition++;
			return fPosition > first;
		};
		if (Peek() == '-')
			fPosition++;

		// No zeros in front
		if (Peek() == '0')
			fPosition++;
		else if (!readDigits())
			return false;
		if (Peek() == '.') {
			fPosition++;
			if (!readDigits())
				return false;
		}
		if (Peek() == 'e' || Peek() == 'E') {
			fPosition++;
			if (Peek() == '+' || Peek() == '-')
				fPosition++;
			if (!readDigits())
				return false;
		}
		fOutput += fText.substr(start, fPosition - start);
		return true;
	}

	bool ReadString()
	{
		fOutput += '"';
		fPosition++;
		while (fPosition < fText.size()) {
			const char character = fText[fPosition];
			if (character == '"') {
				fPosition++;
				fOutput += '"';
				return true;
			}
			if (character >= 0 && character < ' ')
				return false;
			if (character != '\\') {
				fOutput += character;
				fPosition++;
			} else if (!ReadEscape()) {
				return false;
			}
		}
		return false;
	}

	// The number of a \uXXXX escape at a position
	std::optional<unsigned> UnicodeEscapeAt(size_t position) const
	{
		if (fText.substr(position, 2) != "\\u" || position + 6 > fText.size())
			return std::nullopt;
		unsigned number = 0;
		for (const char digit : fText.substr(position + 2, 4)) {
			const char lower = Ascii::ToLower(digit);
			if (!Ascii::IsDigit(lower) && (lower < 'a' || lower > 'f'))
				return std::nullopt;
			number = number * 16 + (Ascii::IsDigit(lower) ? lower - '0' : lower - 'a' + 10);
		}
		return number;
	}

	bool ReadEscape()
	{
		const char kind = fPosition + 1 < fText.size() ? fText[fPosition + 1] : '\0';
		if (kind == '/') {
			fOutput += '/';
			fPosition += 2;
			return true;
		}
		if (kind != 'u') {
			if (kind == '\0' || std::string_view("\"\\bfnrt").find(kind) == std::string_view::npos)
				return false;
			fOutput += fText.substr(fPosition, 2);
			fPosition += 2;
			return true;
		}

		// A character by its number. Characters beyond U+FFFF are written as two of them.
		const std::optional<unsigned> first = UnicodeEscapeAt(fPosition);
		if (!first)
			return false;
		size_t length = 6;
		unsigned codePoint = *first;
		if (codePoint >= 0xd800 && codePoint < 0xdc00) {
			const std::optional<unsigned> second = UnicodeEscapeAt(fPosition + 6);
			if (second && *second >= 0xdc00 && *second < 0xe000) {
				codePoint = 0x10000 + ((codePoint - 0xd800) << 10) + (*second - 0xdc00);
				length = 12;
			}
		}

		// What cannot be shown, or would end the string, stays an escape
		const bool isShown = codePoint >= ' ' && codePoint != 0x7f && codePoint != '"' && codePoint != '\\'
			&& (codePoint < 0xd800 || codePoint > 0xdfff);
		if (isShown)
			Utf8::Append(fOutput, codePoint);
		else
			fOutput += fText.substr(fPosition, length);
		fPosition += length;
		return true;
	}

	const std::string_view fText;
	size_t fPosition = 0;
	std::string fOutput;
	std::vector<char> fOpen;
	bool fIsFirst = false;
};


// The end of the string that starts at a position. Without a closing quote it ends with its line.
size_t
StringEnd(std::string_view text, size_t start)
{
	size_t index = start + 1;
	while (index < text.size()) {
		const char character = text[index];
		if (character == '"')
			return index + 1;
		if (character == '\r' || character == '\n')
			return index;
		const bool skipsNext = character == '\\' && index + 1 < text.size() && text[index + 1] != '\r' && text[index + 1] != '\n';
		index += skipsNext ? 2 : 1;
	}
	return text.size();
}

} // namespace


bool
MightBeJson(std::string_view text)
{
	const auto first = std::find_if_not(text.begin(), text.end(), Ascii::IsSpace);
	return first != text.end() && (*first == '{' || *first == '[');
}


FormattedText
Format(std::string_view text)
{
	FormattedText result;
	if (!MightBeJson(text))
		return result;
	Formatter formatter(text);
	if (formatter.Run()) {
		result.text = std::move(formatter.Output());
		result.spans = Colorize(*result.text);
		return result;
	}

	if (formatter.IsTooDeep()) {
		result.error = "This JSON is nested too deeply to be shown.";
		return result;
	}

	// Where the text stops being JSON, counted from 1
	const std::string_view before = text.substr(0, formatter.Position());
	const size_t lineStart = before.rfind('\n') == std::string_view::npos ? 0 : before.rfind('\n') + 1;
	result.error = "Not valid JSON: line " + std::to_string(std::count(before.begin(), before.end(), '\n') + 1)
		+ ", position " + std::to_string(before.size() - lineStart + 1) + ".";
	return result;
}


std::vector<ColorSpan>
Colorize(std::string_view text)
{
	std::vector<ColorSpan> spans;
	size_t index = 0;
	while (index < text.size()) {
		const char character = text[index];
		size_t end = index + 1;
		if (std::string_view("{}[]").find(character) != std::string_view::npos) {
			spans.push_back({ CodeColor::Bracket, index, 1 });
		} else if (character == ':' || character == ',') {
			spans.push_back({ CodeColor::Punctuation, index, 1 });
		} else if (character == '"') {
			// A string is a name when a colon follows
			end = StringEnd(text, index);
			const size_t next = text.find_first_not_of(" \t\r\n", end);
			const bool isName = next != std::string_view::npos && text[next] == ':';
			spans.push_back({ isName ? CodeColor::PropertyName : CodeColor::String, index, end - index });
		} else if (character == '-' || Ascii::IsDigit(character)) {
			end = std::min(text.find_first_not_of("0123456789.eE+-", end), text.size());
			spans.push_back({ CodeColor::Number, index, end - index });
		} else if (Ascii::IsLetter(character)) {
			// Whole words only
			while (end < text.size() && (Ascii::IsLetter(text[end]) || Ascii::IsDigit(text[end])))
				end++;
			const std::string_view word = text.substr(index, end - index);
			if (word == "true" || word == "false" || word == "null")
				spans.push_back({ CodeColor::Literal, index, end - index });
		}
		index = end;
	}
	return spans;
}

} // namespace spyhop::JsonText
