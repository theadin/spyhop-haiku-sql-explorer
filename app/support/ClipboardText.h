#pragma once

#include <string>

namespace spyhop {

// Puts UTF-8 text on the clipboard
void CopyToClipboard(const std::string& text);

// The text on the clipboard; empty when there is none
std::string TextFromClipboard();

} // namespace spyhop
