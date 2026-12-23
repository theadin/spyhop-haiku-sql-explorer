#include "core/text/TextFind.h"

#include <algorithm>

#include "core/text/NumberText.h"

namespace spyhop {

void
TextFind::Search(std::string_view text, size_t from)
{
	fMatches.clear();
	fCurrent = -1;
	const TextSearch search(fText, fOptions, true);
	fError = search.Error();
	size_t position = 0;
	while (fMatches.size() < kMaxMatchCount) {
		const std::optional<TextSearch::Match> match = search.Find(text, position);
		if (!match)
			break;

		// A regular expression can find an empty place, which cannot be shown
		if (match->length > 0)
			fMatches.push_back(*match);
		position = match->start + std::max<size_t>(1, match->length);
	}
	if (fMatches.empty())
		return;
	const auto found = std::lower_bound(fMatches.begin(), fMatches.end(), from,
		[](const TextSearch::Match& match, size_t offset) { return match.start < offset; });
	fCurrent = found == fMatches.end() ? 0 : static_cast<int>(found - fMatches.begin());
}


void
TextFind::Step(bool isForward)
{
	const int count = static_cast<int>(fMatches.size());
	if (count > 0)
		fCurrent = (fCurrent + (isForward ? 1 : count - 1)) % count;
}


std::optional<TextSearch::Match>
TextFind::Current() const
{
	return fCurrent >= 0 ? std::optional(fMatches[fCurrent]) : std::nullopt;
}


std::string
TextFind::StatusText() const
{
	if (fText.empty())
		return "";
	return fError ? *fError : StatusText(fMatches.size(), fCurrent, fMatches.size() >= kMaxMatchCount);
}


std::string
TextFind::StatusText(size_t matchCount, int current, bool isLimited)
{
	if (matchCount == 0)
		return "No results";
	const std::string total = NumberText::WithThousands(matchCount) + (isLimited ? "+" : "");
	if (current >= 0)
		return NumberText::WithThousands(current + 1) + " of " + total;
	return total + (matchCount == 1 ? " match" : " matches");
}

} // namespace spyhop
