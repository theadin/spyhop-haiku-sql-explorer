// Ported from GridSelectionTests.cs in the C# app.
#include <doctest/doctest.h>

#include <vector>

#include "core/grid/GridSelection.h"

using namespace spyhop;
using Ranges = std::vector<GridRange>;
using Numbers = std::vector<int>;

namespace {

// A grid of 10 rows and 5 columns with nothing selected
struct Fixture {
	GridSelection selection;

	Fixture() { selection.Reset(10, 5); }
};

} // namespace


// ---- Click, Shift, Ctrl ----

TEST_CASE_FIXTURE(Fixture, "Grid selection: a click selects only that cell")
{
	selection.SelectCell(2, 3);
	selection.SelectCell(4, 1);
	CHECK(selection.Ranges() == Ranges{ { 4, 1, 4, 1 } });
	CHECK(selection.Anchor() == GridCell{ 4, 1 });
	CHECK(selection.Active() == GridCell{ 4, 1 });
	CHECK_FALSE(selection.IsSelected(2, 3));
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: Shift selects the block from the anchor in either direction")
{
	selection.SelectCell(5, 3);
	selection.ExtendTo(2, 1);
	CHECK(selection.Ranges() == Ranges{ { 2, 1, 5, 3 } });
	CHECK(selection.Anchor() == GridCell{ 5, 3 });
	CHECK(selection.Active() == GridCell{ 2, 1 });

	// Shift+click again moves the far corner; the anchor stays
	selection.ExtendTo(7, 4);
	CHECK(selection.Ranges() == Ranges{ { 5, 3, 7, 4 } });
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: dragging extends to every cell the mouse passes")
{
	selection.SelectCell(1, 1);
	selection.ExtendTo(1, 2);
	selection.ExtendTo(2, 2);
	selection.ExtendTo(3, 3);
	CHECK(selection.Ranges() == Ranges{ { 1, 1, 3, 3 } });
	CHECK(selection.SelectedCellCount() == 9);
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: Shift without an anchor just selects the cell")
{
	selection.ExtendTo(3, 2);
	CHECK(selection.Ranges() == Ranges{ { 3, 2, 3, 2 } });
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: Ctrl adds a cell and takes it out again")
{
	selection.SelectCell(1, 1);
	selection.ToggleCell(4, 4);
	CHECK(selection.Ranges() == Ranges{ { 1, 1, 1, 1 }, { 4, 4, 4, 4 } });
	CHECK(selection.IsSelected(1, 1));
	CHECK(selection.IsSelected(4, 4));
	CHECK_FALSE(selection.IsSelected(1, 4));
	CHECK(selection.SelectedCellCount() == 2);

	selection.ToggleCell(4, 4);
	CHECK(selection.Ranges() == Ranges{ { 1, 1, 1, 1 } });
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: Ctrl on a cell inside a bigger block keeps it selected")
{
	selection.SelectCell(1, 1);
	selection.ExtendTo(3, 3);
	selection.ToggleCell(2, 2);
	CHECK(selection.Ranges() == Ranges{ { 1, 1, 3, 3 } });
	CHECK(selection.Active() == GridCell{ 2, 2 });
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: Ctrl+Shift changes only the block being extended")
{
	selection.SelectCell(0, 0);
	selection.ToggleCell(5, 1);
	selection.ExtendTo(7, 3, true);
	CHECK(selection.Ranges() == Ranges{ { 0, 0, 0, 0 }, { 5, 1, 7, 3 } });
}

// ---- Rows and everything ----

TEST_CASE_FIXTURE(Fixture, "Grid selection: a row number selects the whole row")
{
	selection.SelectCell(0, 0);
	selection.SelectRow(3);
	CHECK(selection.Ranges() == Ranges{ { 3, 0, 3, 4 } });
	CHECK(selection.IsRowFullySelected(3));
	CHECK_FALSE(selection.IsRowFullySelected(2));
	CHECK(selection.SelectedRows() == Numbers{ 3 });
	CHECK(selection.SelectedCellCount() == 5);
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: Shift and Ctrl on row numbers")
{
	selection.SelectRow(2);
	selection.SelectRow(5, true);
	CHECK(selection.Ranges() == Ranges{ { 2, 0, 5, 4 } });
	CHECK(selection.SelectedRows() == Numbers{ 2, 3, 4, 5 });

	selection.SelectRow(1);
	selection.SelectRow(6, false, true);
	CHECK(selection.SelectedRows() == Numbers{ 1, 6 });
	CHECK(selection.SelectedCellCount() == 10);
}

TEST_CASE("Grid selection: select all")
{
	GridSelection selection;
	selection.Reset(1000, 60);
	selection.SelectAll();
	CHECK(selection.Ranges() == Ranges{ { 0, 0, 999, 59 } });
	CHECK(selection.SelectedCellCount() == 60000);
	CHECK(selection.IsSelected(999, 59));
	CHECK(selection.IsRowFullySelected(500));
	CHECK(selection.IsAllSelected());

	// Nothing to select in an empty grid
	selection.Reset(0, 3);
	selection.SelectAll();
	CHECK_FALSE(selection.HasSelection());
	CHECK_FALSE(selection.IsAllSelected());
}

// ---- Keyboard ----

TEST_CASE_FIXTURE(Fixture, "Grid selection: arrow keys move the cell and stay inside the grid")
{
	selection.SelectCell(0, 0);
	selection.Move(-1, -1, false);
	CHECK(selection.Active() == GridCell{ 0, 0 });
	selection.Move(1, 0, false);
	selection.Move(0, 1, false);
	CHECK(selection.Ranges() == Ranges{ { 1, 1, 1, 1 } });
	selection.MoveTo(100, 100, false);
	CHECK(selection.Active() == GridCell{ 9, 4 });
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: Shift with an arrow key grows the block from the anchor")
{
	selection.SelectCell(2, 2);
	selection.Move(1, 0, true);
	selection.Move(1, 1, true);
	CHECK(selection.Ranges() == Ranges{ { 2, 2, 4, 3 } });
	CHECK(selection.Anchor() == GridCell{ 2, 2 });
	CHECK(selection.Active() == GridCell{ 4, 3 });
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: a key press with nothing selected selects the first cell")
{
	selection.Move(0, 0, false);
	CHECK(selection.Ranges() == Ranges{ { 0, 0, 0, 0 } });
}

// ---- Questions ----

TEST_CASE_FIXTURE(Fixture, "Grid selection: overlapping blocks count each cell once")
{
	selection.SelectCell(0, 0);
	selection.ExtendTo(2, 2);
	selection.ToggleCell(5, 4);
	selection.ExtendTo(1, 1, true);

	// 9 cells, and rows 1 to 5 of columns 1 to 4 = 20 cells; 4 overlap
	CHECK(selection.SelectedCellCount() == 9 + 20 - 4);
	CHECK(selection.SelectedRows() == Numbers{ 0, 1, 2, 3, 4, 5 });
	CHECK(selection.SelectedColumns() == Numbers{ 0, 1, 2, 3, 4 });
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: selected rows and columns are listed in grid order")
{
	selection.SelectCell(7, 0);
	selection.ToggleCell(2, 3);
	selection.ToggleCell(2, 4);
	CHECK(selection.SelectedRows() == Numbers{ 2, 7 });
	CHECK(selection.SelectedColumns() == Numbers{ 0, 3, 4 });
}

// ---- The grid changes ----

TEST_CASE_FIXTURE(Fixture, "Grid selection: a new result clears the selection")
{
	selection.SelectAll();
	selection.Reset(3, 2);
	CHECK_FALSE(selection.HasSelection());
	CHECK_FALSE(selection.Anchor().has_value());
	CHECK(selection.RowCount() == 3);
	CHECK(selection.SelectedCellCount() == 0);
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: growing keeps the selection and shrinking cuts it")
{
	selection.SelectCell(8, 1);
	selection.ExtendTo(9, 3);
	selection.Resize(11, 5);
	CHECK(selection.Ranges() == Ranges{ { 8, 1, 9, 3 } });

	selection.Resize(9, 5);
	CHECK(selection.Ranges() == Ranges{ { 8, 1, 8, 3 } });
	CHECK(selection.Anchor() == GridCell{ 8, 1 });
	CHECK_FALSE(selection.Active().has_value());

	selection.Resize(8, 5);
	CHECK_FALSE(selection.HasSelection());
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: cells outside the grid are ignored")
{
	selection.SelectCell(2, 2);
	selection.SelectCell(99, 0);
	selection.ExtendTo(0, 99);
	selection.ToggleCell(-1, 0);
	selection.SelectRow(10);
	CHECK(selection.Ranges() == Ranges{ { 2, 2, 2, 2 } });
}

TEST_CASE_FIXTURE(Fixture, "Grid selection: every change is reported once")
{
	int changes = 0;
	selection.SetChangeHandler([&] { changes++; });
	selection.SelectCell(1, 1);
	selection.ExtendTo(2, 2);
	selection.Clear();
	CHECK(changes == 3);
}
