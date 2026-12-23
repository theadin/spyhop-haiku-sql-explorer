#pragma once

#include <string_view>
#include <vector>

#include "core/viewer/JsonText.h"

// Formats XML for reading. Only a whole document with one root element counts. A DTD is left out and nothing outside the
// text is ever loaded, so a value from a database cannot make the app read files or use the network.
namespace spyhop::XmlText {

// A quick look at the first character that is not blank
bool MightBeXml(std::string_view text);

// Two blanks of indentation. An element with text in it stays on one line.
FormattedText Format(std::string_view text);

// The coloured pieces of XML text, in order. Never fails.
std::vector<ColorSpan> Colorize(std::string_view text);

} // namespace spyhop::XmlText
