#include "core/text/TextSearch.h"

#include <algorithm>
#include <vector>

#include "core/text/Ascii.h"
#include "core/text/Utf8.h"

namespace spyhop {

namespace {

// Turns a regular expression as people write it today into one the C library understands
class PatternTranslator {
public:
	explicit PatternTranslator(std::string_view pattern) : fPattern(pattern) {}

	// Nothing when it is not valid, or uses something the library does not have
	std::optional<std::string> Run(bool isWholeWord)
	{
		if (isWholeWord)
			Add("\\b(");
		fGroupCount = isWholeWord ? 1 : 0;
		while (fPosition < fPattern.size()) {
			const char character = fPattern[fPosition++];
			bool isValid = true;
			if (character == '\\') {
				isValid = TranslateEscape();
			} else if (character == '[') {
				isValid = TranslateSet();
			} else if (character == '(') {
				isValid = TranslateGroup();
			} else {
				fResult += character;

				// A lazy repeat finds the same texts
				if (std::string_view("*+?}").find(character) != std::string_view::npos && Peek() == '?')
					fPosition++;
			}
			if (!isValid)
				return std::nullopt;
		}
		if (isWholeWord)
			Add(")\\b");
		return fResult;
	}

private:
	char Peek() const { return fPosition < fPattern.size() ? fPattern[fPosition] : '\0'; }
	void Add(std::string_view text) { fResult += text; }

	// The number of hexadecimal digits behind \x or \u, or nothing
	std::optional<unsigned> ReadHex(size_t digitCount)
	{
		const std::string digits(fPattern.substr(fPosition, digitCount));
		if (digits.size() < digitCount || digits.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
			return std::nullopt;
		fPosition += digitCount;
		return static_cast<unsigned>(std::stoul(digits, nullptr, 16));
	}

	// A character that an escape stands for, such as a tab. Nothing when it is something else.
	std::optional<std::string> ReadCharacterEscape(char kind)
	{
		switch (kind) {
			case 't': return "\t";
			case 'n': return "\n";
			case 'r': return "\r";
			case 'f': return "\f";
			case 'v': return "\v";
			case 'x':
			case 'u': {
				const std::optional<unsigned> codePoint = ReadHex(kind == 'x' ? 2 : 4);
				if (!codePoint || *codePoint == 0)
					return std::nullopt;
				std::string character;
				Utf8::Append(character, *codePoint);
				return character;
			}
			default:
				return Ascii::IsLetter(kind) || Ascii::IsDigit(kind) ? std::nullopt : std::optional(std::string(1, kind));
		}
	}

	bool TranslateEscape()
	{
		if (fPosition >= fPattern.size())
			return false;
		const char kind = fPattern[fPosition++];
		if (kind == 'd' || kind == 'D') {
			Add(kind == 'd' ? "[0-9]" : "[^0-9]");
			return true;
		}
		if (std::string_view("wWsSbB").find(kind) != std::string_view::npos) {
			fResult += { '\\', kind };
			return true;
		}
		if (kind == 'A' || kind == 'z' || kind == 'Z') {
			fResult += kind == 'A' ? '^' : '$';
			return true;
		}

		// A group by its number, which our own groups change
		if (kind >= '1' && kind <= '9') {
			const size_t index = kind - '1';
			if (index >= fGroupNumbers.size() || fGroupNumbers[index] > 9)
				return false;
			fResult += { '\\', static_cast<char>('0' + fGroupNumbers[index]) };
			return true;
		}
		const std::optional<std::string> character = ReadCharacterEscape(kind);
		if (!character)
			return false;
		AddLiteral(*character);
		return true;
	}

	// More than one byte is kept together, so a repeat behind it means all of them
	void AddLiteral(const std::string& character)
	{
		if (character.size() > 1) {
			fGroupCount++;
			Add("(" + character + ")");
		} else if (std::string_view(".^$*+?()[]{}|\\").find(character[0]) != std::string_view::npos) {
			Add("\\" + character);
		} else {
			Add(character);
		}
	}

	bool TranslateGroup()
	{
		fGroupCount++;
		fResult += '(';
		if (Peek() != '?') {
			fGroupNumbers.push_back(fGroupCount);
			return true;
		}

		// Only groups without a number; the library has no look-ahead and no names
		if (fPattern.substr(fPosition, 2) != "?:")
			return false;
		fPosition += 2;
		return true;
	}

	// The characters in square brackets. There a backslash means itself for the library, and "]", "^" and "-" depend on
	// their place.
	bool TranslateSet()
	{
		const bool isNegated = Peek() == '^';
		fPosition += isNegated ? 1 : 0;
		std::string set;
		std::vector<std::string> longCharacters;
		bool hasBracket = false;
		bool hasCaret = false;
		bool hasDash = false;
		bool isFirst = true;
		while (true) {
			if (fPosition >= fPattern.size())
				return false;
			const size_t start = fPosition;
			std::string character(1, fPattern[fPosition++]);
			if (character == "]" && !isFirst)
				break;
			isFirst = false;
			bool isLiteral = false;
			if (character == "\\") {
				if (fPosition >= fPattern.size())
					return false;
				const char kind = fPattern[fPosition++];
				if (kind == 'd' || kind == 'w' || kind == 's') {
					set += kind == 'd' ? "0-9" : kind == 'w' ? "[:alnum:]_" : "[:space:]";
					continue;
				}
				const std::optional<std::string> escaped = ReadCharacterEscape(kind);
				if (!escaped)
					return false;
				character = *escaped;
				isLiteral = true;
			} else if (static_cast<unsigned char>(character[0]) > 127) {
				size_t end = start;
				if (Utf8::ReadCharacter(fPattern, end) < 0)
					return false;
				character = std::string(fPattern.substr(start, end - start));
				fPosition = end;
			}

			if (character.size() > 1)
				longCharacters.push_back(character);
			else if (character == "]")
				hasBracket = true;
			else if (character == "^")
				hasCaret = true;
			else if (character == "-" && (isLiteral || set.empty() || Peek() == ']'))
				hasDash = true;
			else
				set += character;
		}

		// The library compares single bytes, so characters of several bytes become alternatives
		if (!longCharacters.empty() && isNegated)
			return false;
		std::string result;
		if (set.empty() && hasCaret && !hasBracket && !hasDash && !isNegated)
			result = "\\^";
		else if (!set.empty() || hasBracket || hasCaret || hasDash)
			result = std::string("[") + (isNegated ? "^" : "") + (hasBracket ? "]" : "") + set + (hasCaret ? "^" : "")
				+ (hasDash ? "-" : "") + "]";
		if (longCharacters.empty()) {
			Add(result);
			return true;
		}
		fGroupCount++;
		for (const std::string& character : longCharacters)
			result += (result.empty() ? "" : "|") + character;
		Add("(" + result + ")");
		return true;
	}

	const std::string_view fPattern;
	size_t fPosition = 0;
	std::string fResult;

	// How many groups the result has, and which of them the groups of the pattern are
	int fGroupCount = 0;
	std::vector<int> fGroupNumbers;
};


// Letters, digits and "_", and every character outside ASCII
bool
IsWordCharacter(char character)
{
	return Ascii::IsWordCharacter(character) && character != '$';
}


// True when neither end of a match is in the middle of a word
bool
IsWholeWord(std::string_view text, size_t start, size_t end)
{
	const auto isInWord = [text](size_t position) {
		return position > 0 && position < text.size() && IsWordCharacter(text[position - 1]) && IsWordCharacter(text[position]);
	};
	return !isInWord(start) && !isInWord(end);
}

} // namespace


TextSearch::TextSearch(const std::string& text, const Options& options, bool isMultiline)
	:
	fText(text),
	fOptions(options)
{
	if (text.empty() || !options.isRegex)
		return;
	const std::optional<std::string> pattern = PatternTranslator(text).Run(options.wholeWord);
	const auto regex = std::make_unique<regex_t>();
	const int flags = REG_EXTENDED | (options.matchCase ? 0 : REG_ICASE) | (isMultiline ? REG_NEWLINE : 0);
	if (!pattern || regcomp(regex.get(), pattern->c_str(), flags) != 0) {
		fError = "Invalid regular expression";
		return;
	}
	fRegex = std::shared_ptr<regex_t>(new regex_t(*regex), [](regex_t* compiled) {
		regfree(compiled);
		delete compiled;
	});
}


std::optional<TextSearch::Match>
TextSearch::Find(std::string_view text, size_t from) const
{
	if (!IsActive() || from > text.size())
		return std::nullopt;
	if (fRegex != nullptr) {
		// The range is given in numbers, because the text does not end with a zero
		regmatch_t range[1];
		range[0].rm_so = static_cast<regoff_t>(from);
		range[0].rm_eo = static_cast<regoff_t>(text.size());
		if (regexec(fRegex.get(), text.data(), 1, range, REG_STARTEND) != 0)
			return std::nullopt;
		return Match{ static_cast<size_t>(range[0].rm_so), static_cast<size_t>(range[0].rm_eo - range[0].rm_so) };
	}
	while (true) {
		const size_t start = fOptions.matchCase ? text.find(fText, from) : Ascii::FindIgnoreCase(text, fText, from);
		if (start == std::string_view::npos)
			return std::nullopt;
		if (!fOptions.wholeWord || IsWholeWord(text, start, start + fText.size()))
			return Match{ start, fText.size() };
		from = start + 1;
	}
}

} // namespace spyhop
