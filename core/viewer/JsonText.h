#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/viewer/CodeColor.h"

namespace spyhop {

// Text that was formatted for reading, or the reason why it could not be
struct FormattedText {
	// Empty when the text is something else
	std::optional<std::string> text;
	std::vector<ColorSpan> spans;

	// Set when the text starts like it, but is not valid
	std::optional<std::string> error;

	// Deeper nesting is refused: every line is indented by its depth, so a small text could need gigabytes
	static constexpr size_t kMaxDepth = 200;
};


// Formats JSON for reading. Only an object or an array counts. It works on the text of the cell, because MariaDB reports a
// JSON column as LONGTEXT, and JSON is often kept in text columns.
namespace JsonText {

// A quick look at the first character that is not blank
bool MightBeJson(std::string_view text);

// Two blanks of indentation. Numbers keep their text, so large ones are not rounded, and \u escapes become characters.
FormattedText Format(std::string_view text);

// The coloured pieces of JSON text, in order. Never fails: what is not JSON gets no colour.
std::vector<ColorSpan> Colorize(std::string_view text);

} // namespace JsonText

} // namespace spyhop
