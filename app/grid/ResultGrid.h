#pragma once

#include <GridView.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/grid/CellEditor.h"
#include "core/edit/ResultEdits.h"
#include "core/grid/GridClipboard.h"
#include "core/grid/GridLayout.h"
#include "core/grid/GridSelection.h"
#include "core/model/ResultSet.h"

class BScrollBar;
class BTextView;

namespace spyhop {

class GridCanvas;

// Shows the rows of a result like a spreadsheet. Only what is on screen is drawn, so the number of rows does not matter,
// and rows can still be arriving while the user looks at the first ones.
class ResultGrid : public BGridView {
public:
	explicit ResultGrid(std::shared_ptr<ResultSet> result);

	// ---- What the owner reacts to; all are optional ----

	std::function<void()> onSelectionChanged;

	// A double click or the Enter key on a cell that cannot be edited. The numbers are those of the rows on screen (see
	// DataRow).
	std::function<void(int row, int column)> onCellInvoked;

	// A cell or row was edited
	std::function<void()> onEdited;

	// What the user typed or pasted cannot be a value of the column
	std::function<void(const std::string& message)> onValueRefused;

	// ---- Rows ----

	const ResultSet& Result() const { return *fEdits.Result(); }

	// Shows the rows that arrived since the last call
	void Update();

	// No more rows will come. Sorting is possible from now on.
	void SetComplete();

	// Where a row on screen is in the result; they differ when a column is sorted
	int DataRow(int row) const { return fOrder.empty() ? row : fOrder[row]; }

	std::string DisplayText(int row, int column) const;

	// ---- Editing ----

	const ResultEdits& Edits() const { return fEdits; }

	// Says whether the rows can be edited, once that is known
	void SetPlan(EditableResult plan);

	// While edits are being applied, nothing can be edited
	void SetLocked(bool isLocked);

	// Opens the text box on a cell: with its value, or with the character that was typed. False when it cannot be edited.
	bool BeginEdit(int row, int column, const std::optional<std::string>& typed = std::nullopt);

	// Closes the text box, and keeps its text unless the edit is cancelled
	void EndEdit(bool keepsText = true);
	bool IsEditing() const { return fEditedCell.has_value(); }

	void AddRow();
	void DeleteSelectedRows();
	void SetSelectedToNull();

	// One value goes into all selected cells, a block of values in from the top left selected cell
	void PasteText(const std::string& text);

	// Puts the current UTC time into the active cell, when its column holds dates or times
	void EnterCurrentTime();

	void DiscardEdits();

	// See ResultEdits::Accept
	void AcceptEdits(const std::string& readOnlyReason);

	BTextView* Editor() const;

	// What the user looks at, to show it again after the rows were read a second time
	struct Place {
		int topRow = 0;
		int sortedColumn = -1;
		bool isDescending = false;
		std::optional<GridCell> active;
	};
	Place CurrentPlace() const { return { fTopRow, fSortedColumn, fIsDescending, fSelection.Active() }; }
	void ReturnTo(const Place& place);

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

	bool CanEdit(int row, int column) const;
	bool LeaveEditor(CellEditor::Leave leave);
	void SetCellText(int row, int column, const std::string& text);
	void RowsChanged();
	void ApplySort();
	void Edited();
	void SizeColumns();
	void UpdateScrollBars();
	void ScrollToActiveCell();
	double MeasureText(const std::string& text, bool isHeader) const;

	ResultEdits fEdits;
	bool fIsLocked = false;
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

	// The cell the text box is on, and the text it started with
	std::optional<GridCell> fEditedCell;
	std::string fStartText;

	GridCanvas* fCanvas;
	CellEditor* fEditor;
	BScrollBar* fRowBar;
	BScrollBar* fColumnBar;
};

} // namespace spyhop
