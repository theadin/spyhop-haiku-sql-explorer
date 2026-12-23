#include "core/grid/GridFind.h"

#include <algorithm>

#include "core/grid/GridCellText.h"
#include "core/text/TextFind.h"

namespace spyhop {

namespace {

bool
IsBefore(GridCell cell, GridCell other)
{
	return cell.row < other.row || (cell.row == other.row && cell.column < other.column);
}

} // namespace


void
GridFind::SetText(const std::string& text)
{
	fText = text;
	SearchFromAnchor();
}


void
GridFind::SetOptions(const TextSearch::Options& options)
{
	fOptions = options;
	SearchFromAnchor();
}


void
GridFind::Open(const std::optional<GridCell>& start)
{
	if (fIsOpen)
		return;
	fAnchor = start;
	fAnchorId = start && start->row < fRows.count ? fRows.idOf(start->row) : -1;
	fIsOpen = true;
	SearchFromAnchor();
}


void
GridFind::Close()
{
	fIsOpen = false;
	SearchFromAnchor();
}


void
GridFind::Step(bool isForward)
{
	const int count = static_cast<int>(fMatches.size());
	if (count == 0)
		return;
	int index = fCurrent;
	if (index >= 0) {
		index += isForward ? 1 : -1;
	} else {
		// The current match is gone: go on from where it was
		index = isForward ? 0 : -1;
		if (const std::optional<GridCell> anchor = AnchorNow())
			index += FirstAtOrAfter(*anchor);
	}
	SetCurrent((index + count) % count);
}


void
GridFind::Update(Rows rows, int firstChangedRow)
{
	const std::optional<GridCell> previous = Current();
	fRows = std::move(rows);
	const std::optional<GridCell> anchor = AnchorNow();
	Search(firstChangedRow);

	// Stay at the same cell, which may be in another row now
	const int index = anchor ? FirstAtOrAfter(*anchor) : -1;
	const bool isMatch = index >= 0 && fMatches[index] == *anchor;
	if (isMatch && previous == anchor) {
		fCurrent = index;
	} else if (isMatch || previous) {
		SetCurrent(isMatch ? index : -1);
	} else {
		fCurrent = -1;
	}
}


bool
GridFind::IsMatch(GridCell cell) const
{
	return std::binary_search(fMatches.begin(), fMatches.end(), cell, IsBefore);
}


std::optional<GridCell>
GridFind::Current() const
{
	return fCurrent >= 0 ? std::optional(fMatches[fCurrent]) : std::nullopt;
}


std::string
GridFind::StatusText() const
{
	if (!fIsOpen || fText.empty())
		return "";
	if (fHasError)
		return *TextSearch(fText, fOptions).Error();
	return TextFind::StatusText(fMatches.size(), fCurrent, fIsLimited);
}


void
GridFind::Search(int firstRow)
{
	// Keep what was found before the first row to look at
	fMatches.erase(std::lower_bound(fMatches.begin(), fMatches.end(), GridCell{ firstRow, 0 }, IsBefore), fMatches.end());
	const TextSearch search(fText, fOptions);
	fHasError = search.Error().has_value();
	fIsLimited = fMatches.size() >= kMaxMatchCount;
	if (!fIsOpen || !search.IsActive()) {
		fMatches.clear();
		return;
	}
	for (int row = firstRow; row < fRows.count && !fIsLimited; row++) {
		for (const int column : fRows.columns) {
			const ResultColumn& info = fRows.columnInfo[column];
			const CellValue value = info.kind == ValueKind::Binary ? CellValue() : fRows.valueOf(row, column);
			if (!value)
				continue;

			// Bits are shown as a number; everything else is text already and needs no copy
			const bool isFound = info.kind == ValueKind::Bit
				? search.Find(GridCellText::ClipboardText(value, info)).has_value() : search.Find(*value).has_value();
			if (isFound)
				fMatches.push_back({ row, column });
			if (fMatches.size() >= kMaxMatchCount) {
				fIsLimited = true;
				break;
			}
		}
	}
}


void
GridFind::SearchFromAnchor()
{
	const GridCell start = AnchorNow().value_or(GridCell{});
	Search(0);
	SetCurrent(FirstAtOrAfter(start));
}


void
GridFind::SetCurrent(int index)
{
	fCurrent = index;
	if (index >= 0) {
		fAnchor = fMatches[index];
		fAnchorId = fRows.idOf(fAnchor->row);
	}
	if (onMoved)
		onMoved();
}


int
GridFind::FirstAtOrAfter(GridCell cell) const
{
	if (fMatches.empty())
		return -1;
	const auto found = std::lower_bound(fMatches.begin(), fMatches.end(), cell, IsBefore);
	return found == fMatches.end() ? 0 : static_cast<int>(found - fMatches.begin());
}


std::optional<GridCell>
GridFind::AnchorNow() const
{
	if (!fAnchor || fAnchorId < 0 || (fAnchor->row < fRows.count && fRows.idOf(fAnchor->row) == fAnchorId))
		return fAnchor;
	for (int row = 0; row < fRows.count; row++) {
		if (fRows.idOf(row) == fAnchorId)
			return GridCell{ row, fAnchor->column };
	}
	return fAnchor;
}

} // namespace spyhop
