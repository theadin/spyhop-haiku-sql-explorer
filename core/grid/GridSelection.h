#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace spyhop {

// One cell of the results grid: zero-based row and column
struct GridCell {
	int row = 0;
	int column = 0;

	bool operator==(const GridCell&) const = default;
};


// A rectangle of cells; the first and last row and column are both included
struct GridRange {
	int firstRow = 0;
	int firstColumn = 0;
	int lastRow = 0;
	int lastColumn = 0;

	// The rectangle that has the two cells as opposite corners, in either order
	static GridRange Between(GridCell a, GridCell b);

	bool Contains(int row, int column) const;

	bool operator==(const GridRange&) const = default;
};


// Which cells of the results grid are selected, with the rules of a spreadsheet: a click selects one cell, Shift extends
// the selection from where it started, Ctrl adds another cell or block, a row number selects the whole row, the top-left
// corner selects everything, and the arrow keys move the active cell. The selection is a list of rectangles, and the last
// one is the one being extended.
class GridSelection {
public:
	// Called after every change of the selection
	void SetChangeHandler(std::function<void()> handler);

	int RowCount() const { return fRowCount; }
	int ColumnCount() const { return fColumnCount; }

	// The cell where the current selection started; Shift extends from here. Empty when nothing was selected yet.
	const std::optional<GridCell>& Anchor() const { return fAnchor; }

	// The cell the keyboard moves from. Empty when nothing was selected yet.
	const std::optional<GridCell>& Active() const { return fActive; }

	// The selected rectangles in the order they were added. They may overlap.
	const std::vector<GridRange>& Ranges() const { return fRanges; }
	bool HasSelection() const { return !fRanges.empty(); }

	// ---- The grid the selection belongs to ----

	// The grid has new content (a new result, or a sorted one): nothing is selected any more
	void Reset(int rowCount, int columnCount);

	// The grid got more or fewer rows or columns: the selection stays, cut to what still exists
	void Resize(int rowCount, int columnCount);

	// ---- Mouse and keyboard actions. Cells outside the grid are ignored. ----

	// Click: the cell becomes the only selected one
	void SelectCell(int row, int column);

	// Shift+click or drag: the block from the anchor to this cell is selected. Other blocks are dropped, unless keepOthers
	// is set (Ctrl+Shift): then only the block that is being extended changes.
	void ExtendTo(int row, int column, bool keepOthers = false);

	// Ctrl+click: a cell that is not selected is added as a block of its own, a cell that is a block of its own is taken
	// out again, and a cell inside a bigger block just becomes the active cell
	void ToggleCell(int row, int column);

	// Click on a row number: the whole row. With extend (Shift) the rows from the anchor row to this one, with add (Ctrl)
	// in addition to what is selected.
	void SelectRow(int row, bool extend = false, bool add = false);

	void SelectAll();
	void Clear();

	// Arrow and page keys: the active cell moves by this many rows and columns, kept inside the grid. With extend (Shift)
	// the selection grows from the anchor to the new cell. With nothing selected yet the first cell is selected.
	void Move(int rowDelta, int columnDelta, bool extend);

	// Like Move, but to a given cell
	void MoveTo(int row, int column, bool extend);

	// ---- Questions ----

	bool IsSelected(int row, int column) const;
	bool IsRowFullySelected(int row) const;
	bool IsAllSelected() const;

	// The rows and columns that contain at least one selected cell, in grid order, each once
	std::vector<int> SelectedRows() const;
	std::vector<int> SelectedColumns() const;

	// How many different cells are selected
	int64_t SelectedCellCount() const;

private:
	bool Exists(int row, int column) const;
	bool IsEmptyGrid() const { return fRowCount == 0 || fColumnCount == 0; }
	void ReplaceLastRange(const GridRange& range, bool keepOthers);
	void Changed();

	std::function<void()> fChangeHandler;
	int fRowCount = 0;
	int fColumnCount = 0;
	std::vector<GridRange> fRanges;
	std::optional<GridCell> fAnchor;
	std::optional<GridCell> fActive;
};

} // namespace spyhop
