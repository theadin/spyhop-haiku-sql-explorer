#include "core/viewer/LineDiff.h"

#include <algorithm>
#include <cstdint>

#include "core/text/NumberText.h"

namespace spyhop {

namespace {

// The most pairs of lines that are compared exactly
constexpr uint64_t kMaxTableSize = 4000000;


// How long the line break at a position is, or 0
size_t
LineBreakLength(std::string_view text, size_t position)
{
	if (position >= text.size() || (text[position] != '\r' && text[position] != '\n'))
		return 0;
	return text.substr(position, 2) == "\r\n" ? 2 : 1;
}


// An empty text has no lines
std::vector<std::string_view>
SplitLines(std::string_view text)
{
	std::vector<std::string_view> lines;
	if (text.empty())
		return lines;
	size_t start = 0;
	while (true) {
		const size_t end = std::min(text.find_first_of("\r\n", start), text.size());
		lines.push_back(text.substr(start, end - start));
		if (end == text.size())
			return lines;
		start = end + LineBreakLength(text, end);
	}
}


std::string
CountText(int count, const std::string& what)
{
	return NumberText::WithThousands(count) + (count == 1 ? " line " : " lines ") + what;
}

} // namespace


LineDiff
LineDiff::Compute(std::string_view original, std::string_view edited)
{
	LineDiff diff;
	const auto add = [&diff](Kind kind, std::string_view line) {
		if (!diff.lineKinds.empty())
			diff.text += '\n';
		diff.text += kind == Kind::Added ? "+ " : kind == Kind::Removed ? "- " : "  ";
		diff.text += line;
		diff.lineKinds.push_back(kind);
		diff.addedCount += kind == Kind::Added ? 1 : 0;
		diff.removedCount += kind == Kind::Removed ? 1 : 0;
	};

	// The lines that both texts start and end with
	const std::vector<std::string_view> oldLines = SplitLines(original);
	const std::vector<std::string_view> newLines = SplitLines(edited);
	const size_t shorter = std::min(oldLines.size(), newLines.size());
	size_t start = 0;
	while (start < shorter && oldLines[start] == newLines[start])
		start++;
	size_t endLength = 0;
	while (endLength < shorter - start && oldLines[oldLines.size() - 1 - endLength] == newLines[newLines.size() - 1 - endLength])
		endLength++;
	const size_t oldEnd = oldLines.size() - endLength;
	const size_t newEnd = newLines.size() - endLength;
	for (size_t i = 0; i < start; i++)
		add(Kind::Unchanged, oldLines[i]);

	// Between them, the longest sequence of lines that both have. Each number is its length from there to the end.
	size_t oldIndex = start;
	size_t newIndex = start;
	const size_t width = newEnd - start + 1;
	diff.isApproximate = static_cast<uint64_t>(oldEnd - start) * (newEnd - start) > kMaxTableSize;
	if (!diff.isApproximate) {
		std::vector<int> table((oldEnd - start + 1) * width);
		const auto at = [&](size_t i, size_t j) -> int& { return table[(i - start) * width + (j - start)]; };
		for (size_t i = oldEnd; i-- > start;) {
			for (size_t j = newEnd; j-- > start;)
				at(i, j) = oldLines[i] == newLines[j] ? at(i + 1, j + 1) + 1 : std::max(at(i + 1, j), at(i, j + 1));
		}

		// A changed line is first removed, then added
		while (oldIndex < oldEnd && newIndex < newEnd) {
			if (oldLines[oldIndex] == newLines[newIndex]) {
				add(Kind::Unchanged, oldLines[oldIndex++]);
				newIndex++;
			} else if (at(oldIndex + 1, newIndex) >= at(oldIndex, newIndex + 1)) {
				add(Kind::Removed, oldLines[oldIndex++]);
			} else {
				add(Kind::Added, newLines[newIndex++]);
			}
		}
	}
	while (oldIndex < oldEnd)
		add(Kind::Removed, oldLines[oldIndex++]);
	while (newIndex < newEnd)
		add(Kind::Added, newLines[newIndex++]);
	for (size_t i = oldEnd; i < oldLines.size(); i++)
		add(Kind::Unchanged, oldLines[i]);
	return diff;
}


bool
LineDiff::HasSameLines(std::string_view first, std::string_view second)
{
	size_t i = 0;
	size_t j = 0;
	while (i < first.size() && j < second.size()) {
		const size_t firstBreak = LineBreakLength(first, i);
		const size_t secondBreak = LineBreakLength(second, j);
		if ((firstBreak == 0 || secondBreak == 0) && first[i] != second[j])
			return false;
		i += std::max<size_t>(1, firstBreak);
		j += std::max<size_t>(1, secondBreak);
	}
	return i == first.size() && j == second.size();
}


std::string
LineDiff::Summary() const
{
	if (!HasChanges())
		return "No changes.";
	std::string summary;
	if (addedCount > 0)
		summary = CountText(addedCount, "added");
	if (removedCount > 0)
		summary += (summary.empty() ? "" : ", ") + CountText(removedCount, "removed");
	summary += ".";
	if (isApproximate)
		summary += " (Too many changes to match line by line: the changed part is shown as removed, then added.)";
	return summary;
}

} // namespace spyhop
