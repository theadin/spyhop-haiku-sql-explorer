#include "app/editor/EditorStyle.h"

#include <Scintilla.h>

#include "app/support/Colours.h"

namespace spyhop::EditorStyle {

sptr_t
SciColour(rgb_color colour)
{
	return colour.red | (colour.green << 8) | (colour.blue << 16);
}


void
SetBase(BScintillaView& view, double fontSize)
{
	// One style, copied to all others
	const rgb_color background = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	const rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	font_family family;
	be_fixed_font->GetFamilyAndStyle(&family, nullptr);
	view.SendMessage(SCI_STYLESETFONT, STYLE_DEFAULT, reinterpret_cast<sptr_t>(family));
	view.SendMessage(SCI_STYLESETSIZEFRACTIONAL, STYLE_DEFAULT, static_cast<sptr_t>(fontSize * SC_FONT_SIZE_MULTIPLIER));
	view.SendMessage(SCI_STYLESETFORE, STYLE_DEFAULT, SciColour(text));
	view.SendMessage(SCI_STYLESETBACK, STYLE_DEFAULT, SciColour(background));
	view.SendMessage(SCI_STYLECLEARALL);

	// The margin with the line numbers
	view.SendMessage(SCI_STYLESETFORE, STYLE_LINENUMBER, SciColour(Colours::Dimmed()));
	view.SendMessage(SCI_STYLESETBACK, STYLE_LINENUMBER, SciColour(mix_color(background, text, 12)));

	// Caret, selection and the line the caret is in
	view.SendMessage(SCI_SETCARETFORE, SciColour(text));
	view.SendMessage(SCI_SETSELBACK, 1, SciColour(mix_color(background, ui_color(B_CONTROL_HIGHLIGHT_COLOR), 110)));
	view.SendMessage(SCI_SETCARETLINEVISIBLE, 1);
	view.SendMessage(SCI_SETCARETLINEBACK, SciColour(mix_color(background, text, 10)));
}


void
MakeFonts(BScintillaView& view)
{
	view.SendMessage(SCI_TEXTHEIGHT, 0);
}


rgb_color
Keyword()
{
	return Colours::IsDark() ? make_color(110, 170, 255) : make_color(0, 80, 200);
}


rgb_color
Name()
{
	return Colours::IsDark() ? make_color(80, 200, 190) : make_color(0, 120, 120);
}


rgb_color
Function()
{
	return Colours::IsDark() ? make_color(220, 190, 110) : make_color(130, 80, 0);
}


rgb_color
String()
{
	return Colours::IsDark() ? make_color(230, 150, 120) : make_color(170, 40, 20);
}


rgb_color
Number()
{
	return Colours::IsDark() ? make_color(200, 150, 240) : make_color(130, 0, 150);
}


rgb_color
Comment()
{
	return Colours::IsDark() ? make_color(120, 190, 110) : make_color(0, 115, 0);
}

} // namespace spyhop::EditorStyle
