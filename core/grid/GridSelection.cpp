#include "core/grid/GridSelection.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace spyhop {

namespace {

// First and last number, both included
using Interval = std::pair<int, int>;


// The numbers inside the intervals, sorted, each once
std::vector<int>
Merge(std::vector<Interval> intervals)
{
	std::sort(intervals.begin(), intervals.end());

	std::vector<int> numbers;
	int next = std::numeric_limits<int>::min();
	for (const auto& [first, last] : intervals) {
		for (int number = std::max(first, next); number <= last; number++)
			numbers.push_back(number);
		next = std::max(next, last + 1);
	}
	return numbers;
}

} // namespace


GridRange
GridRange::Between(GridCell a, GridCell b)
{
	return { std::min(a.row, b.row), std::min(a.column, b.column), std::max(a.row, b.row), std::max(a.column, b.column) };
}


bool
GridRange::Contains(int row, int column) const
{
	return row >= firstRow && row <= lastRow && column >= firstColumn && column <= lastColumn;
}


void
GridSelection::SetChangeHandler(std::function<void()> handler)
{
	fChangeHandler = std::move(handler);
}


// ---- The grid the selection belongs to ----


void
GridSelection::Reset(int rowCount, int columnCount)
{
	fRowCount = std::max(0, rowCount);
	fColumnCount = std::max(0, columnCount);
	Clear();
}


void
GridSelection::Resize(int rowCount, int columnCount)
{
	fRowCount = std::max(0, rowCount);
	fColumnCount = std::max(0, columnCount);

	// Drop the rectangles that are gone and cut the others to the new size
	std::erase_if(fRanges,
		[this](const GridRange& range) { return range.firstRow >= fRowCount || range.firstColumn >= fColumnCount; });
	for (GridRange& range : fRanges) {
		range.lastRow = std::min(range.lastRow, fRowCount - 1);
		range.lastColumn = std::min(range.lastColumn, fColumnCount - 1);
	}

	for (std::optional<GridCell>* cell : { &fAnchor, &fActive }) {
		if (*cell && !Exists((*cell)->row, (*cell)->column))
			cell->reset();
	}
	Changed();
}


// ---- Mouse and keyboard actions ----


void
GridSelection::SelectCell(int row, int column)
{
	if (!Exists(row, column))
		return;
	fRanges = { { row, column, row, column } };
	fAnchor = fActive = GridCell{ row, column };
	Changed();
}


void
GridSelection::ExtendTo(int row, int column, bool keepOthers)
{
	if (!Exists(row, column))
		return;
	if (!fAnchor) {
		SelectCell(row, column);
		return;
	}
	ReplaceLastRange(GridRange::Between(*fAnchor, { row, column }), keepOthers);
	fActive = GridCell{ row, column };
	Changed();
}


void
GridSelection::ToggleCell(int row, int column)
{
	if (!Exists(row, column))
		return;

	// The last block that is exactly this cell is taken out; otherwise the cell is added unless a bigger block has it
	const GridRange single{ row, column, row, column };
	const auto found = std::find(fRanges.rbegin(), fRanges.rend(), single);
	if (found != fRanges.rend())
		fRanges.erase(std::next(found).base());
	else if (!IsSelected(row, column))
		fRanges.push_back(single);

	fAnchor = fActive = GridCell{ row, column };
	Changed();
}


void
GridSelection::SelectRow(int row, bool extend, bool add)
{
	if (!Exists(row, 0))
		return;

	const int lastColumn = fColumnCount - 1;
	if (extend && fAnchor)
		ReplaceLastRange({ std::min(fAnchor->row, row), 0, std::max(fAnchor->row, row), lastColumn }, add);
	else {
		if (!add)
			fRanges.clear();
		fRanges.push_back({ row, 0, row, lastColumn });
		fAnchor = GridCell{ row, 0 };
	}
	fActive = GridCell{ row, 0 };
	Changed();
}


void
GridSelection::SelectAll()
{
	if (IsEmptyGrid())
		return;
	fRanges = { { 0, 0, fRowCount - 1, fColumnCount - 1 } };
	fAnchor = fActive = GridCell{ 0, 0 };
	Changed();
}


void
GridSelection::Clear()
{
	fRanges.clear();
	fAnchor.reset();
	fActive.reset();
	Changed();
}


void
GridSelection::Move(int rowDelta, int columnDelta, bool extend)
{
	const GridCell from = fActive.value_or(GridCell{ 0, 0 });
	MoveTo(from.row + rowDelta, from.column + columnDelta, extend);
}


void
GridSelection::MoveTo(int row, int column, bool extend)
{
	if (IsEmptyGrid())
		return;
	row = std::clamp(row, 0, fRowCount - 1);
	column = std::clamp(column, 0, fColumnCount - 1);
	if (extend)
		ExtendTo(row, column);
	else
		SelectCell(row, column);
}


// ---- Questions ----


bool
GridSelection::IsSelected(int row, int column) const
{
	return std::any_of(fRanges.begin(), fRanges.end(),
		[=](const GridRange& range) { return range.Contains(row, column); });
}


bool
GridSelection::IsRowFullySelected(int row) const
{
	return std::any_of(fRanges.begin(), fRanges.end(), [=, this](const GridRange& range) {
		return row >= range.firstRow && row <= range.lastRow && range.firstColumn == 0 && range.lastColumn == fColumnCount - 1;
	});
}


bool
GridSelection::IsAllSelected() const
{
	const GridRange everything{ 0, 0, fRowCount - 1, fColumnCount - 1 };
	return !IsEmptyGrid() && std::find(fRanges.begin(), fRanges.end(), everything) != fRanges.end();
}


std::vector<int>
GridSelection::SelectedRows() const
{
	std::vector<Interval> intervals;
	for (const GridRange& range : fRanges)
		intervals.emplace_back(range.firstRow, range.lastRow);
	return Merge(std::move(intervals));
}


std::vector<int>
GridSelection::SelectedColumns() const
{
	std::vector<Interval> intervals;
	for (const GridRange& range : fRanges)
		intervals.emplace_back(range.firstColumn, range.lastColumn);
	return Merge(std::move(intervals));
}


int64_t
GridSelection::SelectedCellCount() const
{
	// One block: its area
	if (fRanges.size() == 1) {
		const GridRange& range = fRanges[0];
		return static_cast<int64_t>(range.lastRow - range.firstRow + 1) * (range.lastColumn - range.firstColumn + 1);
	}

	// Several blocks may overlap, so every row counts the columns that are selected in it
	int64_t count = 0;
	for (const int row : SelectedRows()) {
		std::vector<Interval> intervals;
		for (const GridRange& range : fRanges) {
			if (row >= range.firstRow && row <= range.lastRow)
				intervals.emplace_back(range.firstColumn, range.lastColumn);
		}
		count += static_cast<int64_t>(Merge(std::move(intervals)).size());
	}
	return count;
}


bool
GridSelection::Exists(int row, int column) const
{
	return row >= 0 && row < fRowCount && column >= 0 && column < fColumnCount;
}


// The block being extended is always the last one: it is replaced, and the others are dropped unless they are kept
void
GridSelection::ReplaceLastRange(const GridRange& range, bool keepOthers)
{
	if (!keepOthers)
		fRanges.clear();
	else if (!fRanges.empty())
		fRanges.pop_back();
	fRanges.push_back(range);
}


void
GridSelection::Changed()
{
	if (fChangeHandler)
		fChangeHandler();
}

} // namespace spyhop
