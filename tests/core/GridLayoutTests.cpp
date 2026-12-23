// Ported from GridLayoutTests.cs in the C# app.
#include <doctest/doctest.h>

#include <utility>
#include <vector>

#include "core/grid/GridLayout.h"

using namespace spyhop;
using Span = GridLayout::Span;

namespace {

// Three columns of 100, 200 and 50 (the narrowest allowed), and 1000 rows of 20
GridLayout
CreateLayout()
{
	GridLayout layout;
	layout.SetRowHeight(20);
	layout.SetRowCount(1000);
	layout.SetColumnWidths({ 100, 200, 50 });
	return layout;
}

} // namespace


TEST_CASE("Grid layout: columns start where the previous one ends")
{
	const GridLayout layout = CreateLayout();
	CHECK(layout.ColumnCount() == 3);
	CHECK(layout.ColumnLeft(0) == 0);
	CHECK(layout.ColumnLeft(1) == 100);
	CHECK(layout.ColumnLeft(2) == 300);
	CHECK(layout.ContentWidth() == 350);
	CHECK(layout.ContentHeight() == 20000);
}

TEST_CASE("Grid layout: widths are kept between the minimum and the maximum")
{
	GridLayout layout;
	layout.SetColumnWidths({ 10, 50000 });
	CHECK(layout.ColumnWidth(0) == GridLayout::kMinColumnWidth);
	CHECK(layout.ColumnWidth(1) == GridLayout::kMaxResizedColumnWidth);

	// A column dragged wider than the automatic limit keeps that width
	layout.SetColumnWidth(0, 120);
	layout.SetColumnWidth(1, GridLayout::kMaxColumnWidth + 500);
	CHECK(layout.ColumnWidth(0) == 120);
	CHECK(layout.ColumnWidth(1) == GridLayout::kMaxColumnWidth + 500);
	CHECK(layout.ContentWidth() == 120 + GridLayout::kMaxColumnWidth + 500);
}

TEST_CASE("Grid layout: the column and row under a position are found")
{
	const GridLayout layout = CreateLayout();
	const std::pair<double, int> columns[] = {
		{ -1, -1 },
		{ 0, 0 },
		{ 99.9, 0 },
		{ 100, 1 },
		{ 299, 1 },
		{ 300, 2 },
		{ 349.9, 2 },
		{ 350, -1 },
	};
	for (const auto& [x, expected] : columns) {
		CAPTURE(x);
		CHECK(layout.ColumnAt(x) == expected);
	}

	const std::pair<double, int> rows[] = {
		{ -0.1, -1 }, { 0, 0 }, { 19.9, 0 }, { 20, 1 }, { 19999, 999 }, { 20000, -1 },
	};
	for (const auto& [y, expected] : rows) {
		CAPTURE(y);
		CHECK(layout.RowAt(y) == expected);
	}
}

TEST_CASE("Grid layout: only what is inside the visible part is visible")
{
	const GridLayout layout = CreateLayout();

	// A height of 100 shows 5 rows at the top, and 6 when scrolled half a row
	CHECK(layout.VisibleRows(0, 100) == Span{ 0, 4 });
	CHECK(layout.VisibleRows(10, 100) == Span{ 0, 5 });
	CHECK(layout.VisibleRows(1000, 100) == Span{ 50, 54 });
	CHECK(layout.VisibleRows(19900, 100) == Span{ 995, 999 });
	CHECK(layout.VisibleRows(50000, 100) == Span{ 999, 999 });

	CHECK(layout.VisibleColumns(0, 100) == Span{ 0, 0 });
	CHECK(layout.VisibleColumns(0, 101) == Span{ 0, 1 });
	CHECK(layout.VisibleColumns(150, 400) == Span{ 1, 2 });
	CHECK(layout.VisibleColumns(300, 400) == Span{ 2, 2 });

	// An empty grid, or no space to show it
	CHECK(GridLayout().VisibleRows(0, 100) == Span{ 0, -1 });
	CHECK(GridLayout().VisibleColumns(0, 100) == Span{ 0, -1 });
	CHECK(GridLayout().ColumnAt(0) == -1);
	CHECK(layout.VisibleRows(0, 0) == Span{ 0, -1 });
}

TEST_CASE("Grid layout: a column edge is found within the tolerance")
{
	const GridLayout layout = CreateLayout();
	CHECK(layout.ResizeEdgeColumn(98, 4) == 0);
	CHECK(layout.ResizeEdgeColumn(302, 4) == 1);
	CHECK(layout.ResizeEdgeColumn(350, 4) == 2);
	CHECK(layout.ResizeEdgeColumn(50, 4) == -1);
}

TEST_CASE("Grid layout: a wide table")
{
	GridLayout layout;
	layout.SetRowCount(10);
	layout.SetColumnWidths(std::vector<double>(5000, 100));
	CHECK(layout.ColumnAt(250050) == 2500);
	CHECK(layout.VisibleColumns(250000, 400) == Span{ 2500, 2503 });
}
