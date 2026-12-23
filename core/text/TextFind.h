#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/text/TextSearch.h"

namespace spyhop {

// All places of a text in one long text, and the one the user is at. For the find bar of the SQL editor; GridFind does the
// same for the cells of a result.
class TextFind {
public:
	// The search stops here
	static constexpr size_t kMaxMatchCount = 100000;

	// What to look for. Search has to be called afterwards.
	void SetText(const std::string& text) { fText = text; }
	const std::string& Text() const { return fText; }
	void SetOptions(const TextSearch::Options& options) { fOptions = options; }
	const TextSearch::Options& Options() const { return fOptions; }

	// Looks through a text. The first match at or behind an offset becomes the current one, or the first of all.
	void Search(std::string_view text, size_t from);

	// To the next or previous match, around the ends
	void Step(bool isForward);

	const std::vector<TextSearch::Match>& Matches() const { return fMatches; }
	std::optional<TextSearch::Match> Current() const;
	bool HasError() const { return fError.has_value(); }

	// "3 of 120", "No results", what is wrong with the regular expression, or empty
	std::string StatusText() const;

	// The same for any list of matches. The current one is -1 when there is none.
	static std::string StatusText(size_t matchCount, int current, bool isLimited);

private:
	std::string fText;
	TextSearch::Options fOptions;
	std::vector<TextSearch::Match> fMatches;
	std::optional<std::string> fError;
	int fCurrent = -1;
};

} // namespace spyhop
