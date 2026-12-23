#pragma once

#include <InterfaceDefs.h>
#include <ScintillaView.h>

// What all text views made with Scintilla have in common
namespace spyhop::EditorStyle {

// Scintilla takes colours as 0xBBGGRR
sptr_t SciColour(rgb_color colour);

// The fixed font, the system's document colours in all styles, and the colours of caret, selection and line numbers
void SetBase(BScintillaView& view, double fontSize);

// Makes the fonts, which Scintilla can only do when its inner view is in a window. When it needed them earlier, for example
// to place the caret, it takes them for made and crashes later. Call this in AllAttached, after the styles were set again.
void MakeFonts(BScintillaView& view);

// Colours for the parts of a language, brighter on a dark background
rgb_color Keyword();
rgb_color Name();
rgb_color Function();
rgb_color String();
rgb_color Number();
rgb_color Comment();

} // namespace spyhop::EditorStyle
