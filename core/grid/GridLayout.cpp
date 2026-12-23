#include "core/grid/GridLayout.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace spyhop {

namespace {

// Keeps a row or column that only touches the edge of the visible part from counting as visible
constexpr double kEdge = 0.001;

} // namespace


void
GridLayout::SetColumnWidths(const std::vector<double>& widths)
{
	fLefts.assign(1, 0);
	for (const double width : widths)
		fLefts.push_back(fLefts.back() + std::clamp(width, kMinColumnWidth, kMaxResizedColumnWidth));
}


void
GridLayout::SetColumnWidth(int column, double width)
{
	// The columns to the right move by the difference
	const double change = std::clamp(width, kMinColumnWidth, kMaxResizedColumnWidth) - ColumnWidth(column);
	for (size_t i = column + 1; i < fLefts.size(); i++)
		fLefts[i] += change;
}


double
GridLayout::ColumnWidth(int column) const
{
	return fLefts[column + 1] - fLefts[column];
}


int
GridLayout::ColumnAt(double x) const
{
	if (x < 0 || x >= ContentWidth())
		return -1;

	// The last column that starts at or before the position
	return static_cast<int>(std::upper_bound(fLefts.begin(), fLefts.end(), x) - fLefts.begin()) - 1;
}


int
GridLayout::RowAt(double y) const
{
	return y < 0 || y >= ContentHeight() ? -1 : static_cast<int>(y / fRowHeight);
}


GridLayout::Span
GridLayout::VisibleColumns(double offset, double viewWidth) const
{
	if (ColumnCount() == 0 || viewWidth <= 0)
		return {};
	const double lastPosition = std::max(0.0, ContentWidth() - 1);
	return { ColumnAt(std::clamp(offset, 0.0, lastPosition)),
		ColumnAt(std::clamp(offset + viewWidth - kEdge, 0.0, lastPosition)) };
}


GridLayout::Span
GridLayout::VisibleRows(double offset, double viewHeight) const
{
	if (fRowCount == 0 || viewHeight <= 0)
		return {};
	offset = std::max(0.0, offset);
	const double lastRow = fRowCount - 1;
	return { static_cast<int>(std::min(offset / fRowHeight, lastRow)),
		static_cast<int>(std::min((offset + viewHeight - kEdge) / fRowHeight, lastRow)) };
}


int
GridLayout::ResizeEdgeColumn(double x, double tolerance) const
{
	int best = -1;
	double bestDistance = std::numeric_limits<double>::max();
	for (int column = 0; column < ColumnCount(); column++) {
		const double distance = std::abs(fLefts[column + 1] - x);
		if (distance <= tolerance && distance < bestDistance) {
			best = column;
			bestDistance = distance;
		}
	}
	return best;
}

} // namespace spyhop
