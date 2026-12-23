#include "core/grid/ColumnFilter.h"

#include <algorithm>

#include "core/text/Ascii.h"
#include "core/text/NumberText.h"

namespace spyhop {

ColumnFilter::ColumnFilter(const std::vector<ResultColumn>& columns)
{
	for (const ResultColumn& column : columns)
		fNames.push_back(column.name);
	Update();
}


void
ColumnFilter::SetText(std::string_view text)
{
	// The parts between commas and blanks. Characters such as "%" and "*" are no wildcards.
	fText = text;
	fTerms.clear();
	size_t start = 0;
	while ((start = text.find_first_not_of(", \t\r\n", start)) != std::string_view::npos) {
		const size_t end = std::min(text.find_first_of(", \t\r\n", start), text.size());
		const std::string term(text.substr(start, end - start));
		if (std::none_of(fTerms.begin(), fTerms.end(), [&](const auto& other) { return Ascii::EqualsIgnoreCase(other, term); }))
			fTerms.push_back(term);
		start = end;
	}
	Update();
}


void
ColumnFilter::SetOnlyMatching(bool isOnlyMatching)
{
	fIsOnlyMatching = isOnlyMatching;
	Update();
}


bool
ColumnFilter::Matches(std::string_view name) const
{
	return !IsActive()
		|| std::any_of(fTerms.begin(), fTerms.end(), [name](const auto& term) { return Ascii::ContainsIgnoreCase(name, term); });
}


std::optional<std::vector<int>>
ColumnFilter::ShownColumns() const
{
	return IsActive() && fIsOnlyMatching ? std::optional(fMatches) : std::nullopt;
}


bool
ColumnFilter::IsHighlighted(int column) const
{
	return IsActive() && !fIsOnlyMatching && std::binary_search(fMatches.begin(), fMatches.end(), column);
}


void
ColumnFilter::Step(bool isForward)
{
	if (!CanStep())
		return;

	// The next match in that direction, or the first one from the other end
	if (isForward) {
		const auto next = std::upper_bound(fMatches.begin(), fMatches.end(), fCurrent);
		fCurrent = next == fMatches.end() ? fMatches.front() : *next;
	} else {
		const auto next = std::lower_bound(fMatches.begin(), fMatches.end(), fCurrent);
		fCurrent = next == fMatches.begin() ? fMatches.back() : *(next - 1);
	}
}


std::string
ColumnFilter::StatusText() const
{
	const size_t count = fMatches.size();
	const std::string total = NumberText::WithThousands(fNames.size());
	if (!IsActive())
		return "";
	if (count == 0)
		return fIsOnlyMatching ? "No columns match" : "No matches";
	if (!fIsOnlyMatching) {
		const auto position = std::lower_bound(fMatches.begin(), fMatches.end(), fCurrent) - fMatches.begin() + 1;
		return NumberText::WithThousands(position) + " of " + NumberText::WithThousands(count);
	}
	return (count == fNames.size() ? total : NumberText::WithThousands(count) + " of " + total)
		+ (fNames.size() == 1 ? " column" : " columns");
}


void
ColumnFilter::Update()
{
	fMatches.clear();
	for (size_t i = 0; i < fNames.size(); i++) {
		if (Matches(fNames[i]))
			fMatches.push_back(static_cast<int>(i));
	}
	fCurrent = CanStep() ? fMatches.front() : -1;
}

} // namespace spyhop
