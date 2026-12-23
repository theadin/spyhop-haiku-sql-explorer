#pragma once

#include <InterfaceDefs.h>

#include <string>

// Colours that follow the user's Haiku appearance settings, light or dark
namespace spyhop::Colours {

// True when text is drawn on a dark background, so brighter colours are needed for coloured text
bool IsDark();

// Text of less importance on the document background: a column's type, NULL
rgb_color Dimmed();

// Lines between cells
rgb_color GridLine();

rgb_color Error();

// The background of cells and rows that have edits which are not applied yet
rgb_color Modified();
rgb_color Added();
rgb_color Deleted();

// The background of what was found, and of the place the user is at
rgb_color Found();
rgb_color FoundCurrent();

// The line of a chart. Both shades were checked for contrast on a white and on a near-black background.
rgb_color Chart();

} // namespace spyhop::Colours


namespace spyhop {

// Cuts text to at most this many bytes, without cutting a UTF-8 character in two
std::string CutText(const std::string& text, size_t maxBytes);

// The text on one line, with every run of blanks and line breaks as one blank, and shortened with "…"
std::string OneLine(const std::string& text, size_t maxBytes);

} // namespace spyhop
