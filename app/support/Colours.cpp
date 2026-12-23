#include "app/support/Colours.h"

#include "core/text/Ascii.h"

namespace spyhop {

namespace Colours {

bool
IsDark()
{
	return ui_color(B_DOCUMENT_BACKGROUND_COLOR).IsDark();
}


rgb_color
Dimmed()
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR), ui_color(B_DOCUMENT_TEXT_COLOR), 135);
}


rgb_color
GridLine()
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR), ui_color(B_DOCUMENT_TEXT_COLOR), 40);
}


rgb_color
Error()
{
	return IsDark() ? make_color(255, 120, 110) : make_color(190, 20, 20);
}


rgb_color
Modified()
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR), make_color(255, 180, 0), IsDark() ? 70 : 75);
}


rgb_color
Added()
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR), make_color(40, 190, 70), 60);
}


rgb_color
Deleted()
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR), make_color(230, 50, 50), IsDark() ? 70 : 60);
}


rgb_color
Found()
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR), make_color(255, 215, 0), IsDark() ? 95 : 140);
}


rgb_color
FoundCurrent()
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR), make_color(255, 135, 0), IsDark() ? 160 : 190);
}


rgb_color
Chart()
{
	return IsDark() ? make_color(0x33, 0x8c, 0xed) : make_color(0x25, 0x7d, 0xe0);
}

} // namespace Colours


std::string
CutText(const std::string& text, size_t maxBytes)
{
	if (text.size() <= maxBytes)
		return text;

	// Bytes that start with the bits 10 continue a character
	size_t end = maxBytes;
	while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
		end--;
	return text.substr(0, end);
}


std::string
OneLine(const std::string& text, size_t maxBytes)
{
	std::string line;
	for (const char character : Ascii::Trim(text)) {
		if (!Ascii::IsSpace(character))
			line += character;
		else if (!line.ends_with(' '))
			line += ' ';
		if (line.size() > maxBytes)
			return CutText(line, maxBytes) + "…";
	}
	return line;
}

} // namespace spyhop
