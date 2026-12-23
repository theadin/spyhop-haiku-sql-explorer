#include "core/sql/SqlLineCommenter.h"

#include <algorithm>

namespace spyhop::SqlLineCommenter {

namespace {

// The start offset of every line: 0, then the character after each line break (CRLF counts as one break)
std::vector<size_t>
GetLineStarts(std::string_view text)
{
	std::vector<size_t> starts = { 0 };
	for (size_t i = 0; i < text.size(); i++) {
		// Step over the "\n" of a "\r\n" pair, so the pair is a single break
		if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
			i++;
		if (text[i] == '\r' || text[i] == '\n')
			starts.push_back(i + 1);
	}
	return starts;
}


// The index of the line that contains the offset: the last line whose start is at or before it
size_t
LineIndexOf(const std::vector<size_t>& lineStarts, size_t offset)
{
	return std::upper_bound(lineStarts.begin(), lineStarts.end(), offset) - lineStarts.begin() - 1;
}


// The start offset of each line the command touches
std::vector<size_t>
GetAffectedLineStarts(std::string_view text, size_t selectionStart, size_t selectionEnd)
{
	// Put the two ends in order and keep them inside the text
	const size_t start = std::min(std::min(selectionStart, selectionEnd), text.size());
	const size_t end = std::min(std::max(selectionStart, selectionEnd), text.size());

	const std::vector<size_t> lineStarts = GetLineStarts(text);
	const size_t firstLine = LineIndexOf(lineStarts, start);
	size_t lastLine = LineIndexOf(lineStarts, end);

	// A non-empty selection that ends exactly at the start of a line does not reach into that line
	if (end > start && lastLine > firstLine && lineStarts[lastLine] == end)
		lastLine--;

	return std::vector<size_t>(lineStarts.begin() + firstLine, lineStarts.begin() + lastLine + 1);
}

} // namespace


SqlCommentToggle
GetToggle(std::string_view text, size_t selectionStart, size_t selectionEnd)
{
	const std::vector<size_t> lineStarts = GetAffectedLineStarts(text, selectionStart, selectionEnd);

	// Only lines with content decide the direction: a blank line is neither commented nor to be uncommented
	size_t contentLines = 0;
	std::vector<size_t> hashOffsets;
	for (const size_t start : lineStarts) {
		const bool isEmpty = start >= text.size() || text[start] == '\n' || text[start] == '\r';
		if (isEmpty)
			continue;
		contentLines++;
		if (text[start] == '#')
			hashOffsets.push_back(start);
	}

	// Uncomment when there is at least one such line and all of them are commented
	if (contentLines > 0 && hashOffsets.size() == contentLines)
		return { true, hashOffsets };
	return { false, lineStarts };
}

} // namespace spyhop::SqlLineCommenter
