#pragma once

#include <GridView.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/grid/GridClipboard.h"
#include "core/grid/GridLayout.h"
#include "core/grid/GridSelection.h"
#include "core/model/ResultSet.h"

class BScrollBar;

namespace spyhop {

class GridCanvas;

// Shows the rows of a result like a spreadsheet. Only what is on screen is drawn, so the number of rows does not matter,
// and rows can still be arriving while the user looks at the first ones.
class ResultGrid : public BGridView {
public:
	explicit ResultGrid(std::shared_ptr<ResultSet> result);

	// ---- What the owner reacts to; all are optional ----

	std::function<void()> onSelectionChanged;

	// A double click or the Enter key on a cell. The numbers are those of the rows on screen (see DataRow).
	std::function<void(int row, int column)> onCellInvoked;

	// ---- Rows ----

	const ResultSet& Result() const { return *fResult; }

	// Shows the rows that arrived since the last call
	void Update();

	// No more rows will come. Sorting is possible from now on.
	void SetComplete();

	// Where a row on screen is in the result; they differ when a column is sorted
	int DataRow(int row) const { return fOrder.empty() ? row : fOrder[row]; }

	std::string DisplayText(int row, int column) const;

	// ---- Commands ----

	const GridSelection& Selection() const { return fSelection; }
	GridSelection& Selection() { return fSelection; }
	void SelectAll() { fSelection.SelectAll(); }

	// Copies the selected cells to the clipboard
	void Copy(bool withHeaders = false, GridClipboard::Format format = GridClipboard::Format::Tsv);

	// Ascending, then descending, then the order of the server again
	void ToggleSort(int column);
	int SortedColumn() const { return fSortedColumn; }
	bool IsSortedDescending() const { return fIsDescending; }

	// Makes a column as wide as its longest value on screen and in the first rows
	void FitColumn(int column);

	void MakeFocus(bool isFocused = true) override;
	void FrameResized(float width, float height) override;

	BView* Canvas() const;

private:
	friend class GridCanvas;

	void SizeColumns();
	void UpdateScrollBars();
	void ScrollToActiveCell();
	double MeasureText(const std::string& text, bool isHeader) const;

	std::shared_ptr<ResultSet> fResult;
	spyhop::GridLayout fLayout;
	GridSelection fSelection;

	// The result's row for each row on screen; empty in the server's order
	std::vector<int> fOrder;
	int fSortedColumn = -1;
	bool fIsDescending = false;
	bool fIsComplete = false;

	// True once the first rows are there and the columns have their width
	bool fHasColumnWidths = false;

	// The first row on screen, and how many pixels are scrolled off at the left. Rows are not counted in pixels, because the
	// numbers of the view system are too coarse for the height of a million rows.
	int fTopRow = 0;
	float fLeft = 0;

	GridCanvas* fCanvas;
	BScrollBar* fRowBar;
	BScrollBar* fColumnBar;
};

} // namespace spyhop
