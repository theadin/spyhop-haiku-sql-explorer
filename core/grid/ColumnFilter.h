#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/model/ResultColumn.h"

namespace spyhop {

// The box that finds columns in a wide result by a part of their name. Several parts, separated by commas or blanks, find
// any of them. It either hides all other columns, or keeps them and walks through the ones that match.
class ColumnFilter {
public:
	explicit ColumnFilter(const std::vector<ResultColumn>& columns = {});

	void SetText(std::string_view text);
	const std::string& Text() const { return fText; }
	void SetOnlyMatching(bool isOnlyMatching);
	bool IsOnlyMatching() const { return fIsOnlyMatching; }

	// The parts to look for, each one once. Without any, every column matches.
	const std::vector<std::string>& Terms() const { return fTerms; }
	bool IsActive() const { return !fTerms.empty(); }
	bool Matches(std::string_view name) const;
	const std::vector<int>& MatchingColumns() const { return fMatches; }

	// The columns to show, or nothing when all are shown
	std::optional<std::vector<int>> ShownColumns() const;

	// When all columns are shown: the ones that stand out, and the one the user is at (-1 for none)
	bool IsHighlighted(int column) const;
	int Current() const { return fCurrent; }
	bool CanStep() const { return IsActive() && !fIsOnlyMatching && !fMatches.empty(); }
	void Step(bool isForward);

	// "12 of 230 columns", "2 of 5", or empty when there is nothing to look for
	std::string StatusText() const;

private:
	void Update();

	std::vector<std::string> fNames;
	std::string fText;
	std::vector<std::string> fTerms;
	bool fIsOnlyMatching = true;
	std::vector<int> fMatches;
	int fCurrent = -1;
};

} // namespace spyhop
