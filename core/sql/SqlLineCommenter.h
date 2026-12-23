#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace spyhop {

// The change a "toggle line comment" command (Ctrl+/) makes
struct SqlCommentToggle {
	// False: insert a "#" at each offset. True: remove the "#" at each offset.
	bool uncomment = false;
	// In ascending order. Apply them from last to first, so the earlier ones do not shift.
	std::vector<size_t> offsets;
};

namespace SqlLineCommenter {

// Decides what Ctrl+/ does to the lines the selection touches (pass the caret for both ends when nothing is selected).
// If every touched line with content starts with "#", that "#" is removed; otherwise a "#" is added at the very start of
// each line. A line whose start a non-empty selection ends exactly on is left out.
SqlCommentToggle GetToggle(std::string_view text, size_t selectionStart, size_t selectionEnd);

} // namespace SqlLineCommenter

} // namespace spyhop
