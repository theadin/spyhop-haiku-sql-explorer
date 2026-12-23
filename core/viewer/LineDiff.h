#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace spyhop {

// The differences between two texts, line by line. Texts that differ only in their kind of line break (CR, LF or CRLF)
// are the same.
struct LineDiff {
	enum class Kind {
		Unchanged,
		Added,
		Removed
	};

	// Every line of both texts, with "+ ", "- " or two blanks in front, and what each line is
	std::string text;
	std::vector<Kind> lineKinds;
	int addedCount = 0;
	int removedCount = 0;

	// True when there were too many changes to match the lines. The changed part is then removed and added as a whole.
	bool isApproximate = false;

	static LineDiff Compute(std::string_view original, std::string_view edited);

	// Quick enough for every key press
	static bool HasSameLines(std::string_view first, std::string_view second);

	bool HasChanges() const { return addedCount > 0 || removedCount > 0; }

	// "No changes." or "2 lines added, 1 line removed."
	std::string Summary() const;
};

} // namespace spyhop
