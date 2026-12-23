#pragma once

#include <vector>

namespace spyhop {

// The measurements of the results grid: the width of every column and the height of the rows, and the questions a grid
// that draws only what is on screen has to ask. All positions are in the coordinates of the whole table, without
// scrolling and without the column of row numbers.
class GridLayout {
public:
	// Narrowest a column can be
	static constexpr double kMinColumnWidth = 50;
	// Widest a column gets when it is sized from its content
	static constexpr double kMaxColumnWidth = 700;
	// Widest a column can be made by dragging its edge, so long values can be read
	static constexpr double kMaxResizedColumnWidth = 3000;

	// First and last index, both included. Last is smaller than first when there are none.
	struct Span {
		int first = 0;
		int last = -1;

		bool operator==(const Span&) const = default;
	};

	// All rows have the same height, which is what makes a grid of a million rows cheap
	void SetRowHeight(double height) { fRowHeight = height; }
	double RowHeight() const { return fRowHeight; }
	void SetRowCount(int count) { fRowCount = count; }
	int RowCount() const { return fRowCount; }

	// Every width is kept between the minimum and the maximum
	void SetColumnWidths(const std::vector<double>& widths);
	void SetColumnWidth(int column, double width);
	double ColumnWidth(int column) const;
	double ColumnLeft(int column) const { return fLefts[column]; }
	int ColumnCount() const { return static_cast<int>(fLefts.size()) - 1; }

	// Size of all columns and rows together
	double ContentWidth() const { return fLefts.back(); }
	double ContentHeight() const { return fRowCount * fRowHeight; }

	// The column or row at a position, or -1 when there is none
	int ColumnAt(double x) const;
	int RowAt(double y) const;

	// The columns and rows that are at least partly inside the visible part
	Span VisibleColumns(double offset, double viewWidth) const;
	Span VisibleRows(double offset, double viewHeight) const;

	// The column whose right edge is within the tolerance of the position (the grip a column is resized by), or -1. When two
	// edges are that close the nearer one wins.
	int ResizeEdgeColumn(double x, double tolerance) const;

private:
	double fRowHeight = 24;
	int fRowCount = 0;

	// Where each column starts; the extra last entry is the total width
	std::vector<double> fLefts{ 0 };
};

} // namespace spyhop
