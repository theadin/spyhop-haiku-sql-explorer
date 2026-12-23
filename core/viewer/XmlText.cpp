#include "core/viewer/XmlText.h"

#include <algorithm>

#include "core/text/Ascii.h"

namespace spyhop::XmlText {

namespace {

constexpr size_t kNone = std::string_view::npos;


// A simplified set that covers real documents. Every character outside ASCII counts as a letter.
bool
IsNameCharacter(char character)
{
	return (Ascii::IsWordCharacter(character) && character != '$') || character == ':' || character == '-' || character == '.';
}


bool
IsNameStart(char character)
{
	return IsNameCharacter(character) && !Ascii::IsDigit(character) && character != '-' && character != '.';
}


// Reads a document and writes it again with line breaks and indentation
class Formatter {
public:
	explicit Formatter(std::string_view text) : fText(text) {}

	// False with Error() set when the text is not well-formed
	bool Run()
	{
		while (fPosition < fText.size()) {
			const bool isRead = fText[fPosition] == '<' ? ReadMarkup() : ReadText();
			if (!isRead)
				return false;
		}
		if (!fOpen.empty())
			return Fail("the element \"" + std::string(fOpen.back().name) + "\" is not closed");
		return fHasRoot || Fail("there is no element");
	}

	const std::string& Error() const { return fError; }
	std::string& Output() { return fOutput; }

private:
	struct Element {
		std::string_view name;
		// Text was written in it or around it, so more line breaks would change its content
		bool isMixed;
		bool hasContent;
	};

	// Says what is wrong at the current position
	bool Fail(const std::string& reason)
	{
		const std::string_view before = fText.substr(0, fPosition);
		const size_t lineStart = before.rfind('\n') == kNone ? 0 : before.rfind('\n') + 1;
		fError = "Not valid XML: " + reason + " (line " + std::to_string(std::count(before.begin(), before.end(), '\n') + 1)
			+ ", position " + std::to_string(before.size() - lineStart + 1) + ").";
		return false;
	}

	bool StartsWith(std::string_view wanted) const { return fText.substr(fPosition, wanted.size()) == wanted; }

	// Ends the start tag of the element around the new content, and begins a line for it
	void StartContent()
	{
		if (!fOpen.empty()) {
			if (!fOpen.back().hasContent)
				fOutput += '>';
			fOpen.back().hasContent = true;
			if (fOpen.back().isMixed)
				return;
		}
		if (!fOutput.empty()) {
			fOutput += '\n';
			fOutput.append(fOpen.size() * 2, ' ');
		}
	}

	bool ReadMarkup()
	{
		if (StartsWith("<!--"))
			return CopyThrough("-->", "a comment is not closed");
		if (StartsWith("<![CDATA["))
			return ReadCharacterData();
		if (StartsWith("<?"))
			return CopyThrough("?>", "a processing instruction is not closed");
		if (StartsWith("<!"))
			return SkipDocumentType();
		return StartsWith("</") ? ReadEndTag() : ReadStartTag();
	}

	// A comment or a processing instruction, as it is
	bool CopyThrough(std::string_view ending, const std::string& problem)
	{
		const size_t end = fText.find(ending, fPosition + 2);
		if (end == kNone)
			return Fail(problem);
		StartContent();
		fOutput += fText.substr(fPosition, end + ending.size() - fPosition);
		fPosition = end + ending.size();
		return true;
	}

	bool ReadCharacterData()
	{
		if (fOpen.empty())
			return Fail("there is text outside the root element");
		const size_t end = fText.find("]]>", fPosition);
		if (end == kNone)
			return Fail("a CDATA section is not closed");
		fOpen.back().isMixed = true;
		StartContent();
		fOutput += fText.substr(fPosition, end + 3 - fPosition);
		fPosition = end + 3;
		return true;
	}

	// The DTD is left out. It can have quoted text and declarations in square brackets.
	bool SkipDocumentType()
	{
		if (!Ascii::StartsWithIgnoreCase(fText.substr(fPosition), "<!DOCTYPE") || fHasRoot || !fOpen.empty())
			return Fail("this declaration is not allowed here");
		int depth = 0;
		for (size_t i = fPosition; i < fText.size(); i++) {
			const char character = fText[i];
			if (character == '"' || character == '\'') {
				i = fText.find(character, i + 1);
				if (i == kNone)
					break;
			} else if (character == '[') {
				depth++;
			} else if (character == ']') {
				depth--;
			} else if (character == '>' && depth <= 0) {
				fPosition = i + 1;
				return true;
			}
		}
		return Fail("the DOCTYPE is not closed");
	}

	bool ReadEndTag()
	{
		if (fOpen.empty())
			return Fail("there is an end tag without its element");
		const Element element = fOpen.back();
		const size_t tagStart = fPosition;
		fPosition += 2;
		const std::string_view name = ReadName();
		SkipBlanks();
		if (name != element.name || !StartsWith(">")) {
			fPosition = tagStart;
			return Fail("the element \"" + std::string(element.name) + "\" is closed by \"</" + std::string(name) + "\"");
		}
		fPosition++;
		fOpen.pop_back();
		if (!element.hasContent) {
			fOutput += " />";
			return true;
		}
		if (!element.isMixed) {
			fOutput += '\n';
			fOutput.append(fOpen.size() * 2, ' ');
		}
		fOutput += "</" + std::string(name) + '>';
		return true;
	}

	bool ReadStartTag()
	{
		if (fOpen.empty() && fHasRoot)
			return Fail("there is more than one root element");
		fPosition++;
		const std::string_view name = ReadName();
		if (name.empty())
			return Fail("a tag has no name");
		StartContent();
		fHasRoot = true;
		fOutput += '<' + std::string(name);

		std::vector<std::string_view> attributes;
		while (true) {
			const size_t before = fPosition;
			SkipBlanks();
			if (StartsWith("/>")) {
				fPosition += 2;
				fOutput += " />";
				return true;
			}
			if (StartsWith(">")) {
				fPosition++;
				fOpen.push_back({ name, !fOpen.empty() && fOpen.back().isMixed, false });
				return fOpen.size() <= FormattedText::kMaxDepth || Fail("the elements are nested too deeply");
			}
			if (fPosition == before)
				return Fail("the tag \"" + std::string(name) + "\" is not closed");
			if (!ReadAttribute(attributes))
				return false;
		}
	}

	bool ReadAttribute(std::vector<std::string_view>& attributes)
	{
		const std::string_view name = ReadName();
		if (name.empty())
			return Fail("the name of an attribute is missing");
		if (std::find(attributes.begin(), attributes.end(), name) != attributes.end())
			return Fail("the attribute \"" + std::string(name) + "\" is there twice");
		attributes.push_back(name);
		SkipBlanks();
		if (!StartsWith("="))
			return Fail("the attribute \"" + std::string(name) + "\" has no value");
		fPosition++;
		SkipBlanks();
		const char quote = fPosition < fText.size() ? fText[fPosition] : '\0';
		const size_t end = quote == '"' || quote == '\'' ? fText.find(quote, fPosition + 1) : kNone;
		if (end == kNone)
			return Fail("the value of the attribute \"" + std::string(name) + "\" has no quotes around it");
		const std::string_view value = fText.substr(fPosition + 1, end - fPosition - 1);
		if (value.find('<') != kNone)
			return Fail("the value of the attribute \"" + std::string(name) + "\" has a \"<\" in it");
		if (!CheckEntities(value))
			return false;

		// Always in double quotes
		fOutput += ' ' + std::string(name) + "=\"" + Ascii::ReplaceAll(value, "\"", "&quot;") + '"';
		fPosition = end + 1;
		return true;
	}

	bool ReadText()
	{
		const size_t end = std::min(fText.find('<', fPosition), fText.size());
		const std::string_view text = fText.substr(fPosition, end - fPosition);

		// Blanks between tags are only the old indentation
		if (!Ascii::Trim(text).empty()) {
			if (fOpen.empty())
				return Fail("there is text outside the root element");
			if (!CheckEntities(text))
				return false;
			fOpen.back().isMixed = true;
			StartContent();
			fOutput += text;
		}
		fPosition = end;
		return true;
	}

	// Only the entities of XML itself exist, because a DTD is not read
	bool CheckEntities(std::string_view text)
	{
		for (size_t start = text.find('&'); start != kNone; start = text.find('&', start + 1)) {
			const size_t end = text.find(';', start);
			const std::string_view name = end == kNone ? std::string_view() : text.substr(start + 1, end - start - 1);
			const bool isHex = name.starts_with("#x");
			const bool isNumber = name.starts_with('#') && name.size() > (isHex ? 2 : 1)
				&& name.find_first_not_of(isHex ? "0123456789abcdefABCDEF" : "0123456789", isHex ? 2 : 1) == kNone;
			if (!isNumber && name != "amp" && name != "lt" && name != "gt" && name != "quot" && name != "apos") {
				return Fail(name.empty() || name.size() > 40 ? "an \"&\" has to be written as \"&amp;\""
					: "the entity \"&" + std::string(name) + ";\" is not known");
			}
		}
		return true;
	}

	std::string_view ReadName()
	{
		const size_t start = fPosition;
		if (fPosition < fText.size() && IsNameStart(fText[fPosition])) {
			while (fPosition < fText.size() && IsNameCharacter(fText[fPosition]))
				fPosition++;
		}
		return fText.substr(start, fPosition - start);
	}

	void SkipBlanks()
	{
		while (fPosition < fText.size() && Ascii::IsSpace(fText[fPosition]))
			fPosition++;
	}

	const std::string_view fText;
	size_t fPosition = 0;
	std::string fOutput;
	std::string fError;
	std::vector<Element> fOpen;
	bool fHasRoot = false;
};


// Colours a name and gives the offset behind it
size_t
ColorizeName(std::string_view text, size_t start, CodeColor color, std::vector<ColorSpan>& spans)
{
	size_t end = start;
	while (end < text.size() && IsNameCharacter(text[end]))
		end++;
	if (end > start)
		spans.push_back({ color, start, end - start });
	return end;
}


// Colours everything from a start up to and with an ending, and gives the offset behind it
size_t
ColorizeThrough(std::string_view text, size_t start, std::string_view ending, CodeColor color, std::vector<ColorSpan>& spans)
{
	const size_t found = text.find(ending, start + 1);
	const size_t end = found == kNone ? text.size() : found + ending.size();
	spans.push_back({ color, start, end - start });
	return end;
}


// Colours a tag, comment or declaration and gives the offset behind it
size_t
ColorizeMarkup(std::string_view text, size_t start, std::vector<ColorSpan>& spans)
{
	const std::string_view rest = text.substr(start);
	if (rest.starts_with("<!--"))
		return ColorizeThrough(text, start, "-->", CodeColor::Comment, spans);
	if (rest.starts_with("<![CDATA[")) {
		// The brackets only; the content is text
		spans.push_back({ CodeColor::Punctuation, start, 9 });
		const size_t end = text.find("]]>", start + 9);
		if (end == kNone)
			return text.size();
		spans.push_back({ CodeColor::Punctuation, end, 3 });
		return end + 3;
	}
	if (rest.starts_with("<!"))
		return ColorizeThrough(text, start, ">", CodeColor::Punctuation, spans);

	// "<", "</" or "<?" and the name
	const size_t nameStart = start + (rest.starts_with("</") || rest.starts_with("<?") ? 2 : 1);
	spans.push_back({ CodeColor::Punctuation, start, nameStart - start });
	size_t index = ColorizeName(text, nameStart, CodeColor::XmlElement, spans);

	// The attributes
	while (index < text.size()) {
		const char character = text[index];
		if (character == '>') {
			spans.push_back({ CodeColor::Punctuation, index, 1 });
			return index + 1;
		}
		if ((character == '/' || character == '?') && text.substr(index + 1, 1) == ">") {
			spans.push_back({ CodeColor::Punctuation, index, 2 });
			return index + 2;
		}
		if (character == '<')
			return index;
		if (character == '=') {
			spans.push_back({ CodeColor::Punctuation, index, 1 });
			index++;
		} else if (character == '"' || character == '\'') {
			index = ColorizeThrough(text, index, text.substr(index, 1), CodeColor::String, spans);
		} else if (IsNameCharacter(character)) {
			index = ColorizeName(text, index, CodeColor::XmlAttribute, spans);
		} else {
			index++;
		}
	}
	return index;
}

} // namespace


bool
MightBeXml(std::string_view text)
{
	const auto first = std::find_if_not(text.begin(), text.end(), Ascii::IsSpace);
	return first != text.end() && *first == '<';
}


FormattedText
Format(std::string_view text)
{
	FormattedText result;
	if (!MightBeXml(text))
		return result;
	Formatter formatter(text);
	if (formatter.Run()) {
		result.text = std::move(formatter.Output());
		result.spans = Colorize(*result.text);
	} else {
		result.error = formatter.Error();
	}
	return result;
}


std::vector<ColorSpan>
Colorize(std::string_view text)
{
	std::vector<ColorSpan> spans;
	size_t index = 0;
	while (index < text.size()) {
		index = std::min(text.find_first_of("<&", index), text.size());
		if (index == text.size())
			break;
		if (text[index] == '<') {
			index = ColorizeMarkup(text, index, spans);
			continue;
		}

		// An entity such as &amp;
		const size_t end = text.substr(0, index + 34).find_first_of("; <\r\n", index);
		if (end != kNone && text[end] == ';') {
			spans.push_back({ CodeColor::Literal, index, end + 1 - index });
			index = end;
		}
		index++;
	}
	return spans;
}

} // namespace spyhop::XmlText
