#pragma once

#include <GroupView.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

class BScrollView;

namespace spyhop {

class CellEditor;

// A table whose cells can be typed in, checked, or filled from a menu. It holds no content: it asks the owner for what to
// show and tells the owner what the user did. For lists that the user fills in, such as the columns of a table; results use
// the ResultGrid.
class EditTable : public BGroupView {
public:
	struct Choice {
		std::string label;
		bool isMarked = false;
	};

	struct Column {
		enum class Kind {
			Text,
			Check,
			// Only what the menu offers
			Choice,
			// Cannot be changed
			Label
		};

		std::string title;
		float width;
		Kind kind = Kind::Text;
		std::string toolTip = {};
		// The menu of a cell. A text cell can have one too.
		std::function<std::vector<Choice>(int row)> choices = {};
	};

	EditTable(const char* name, std::vector<Column> columns);

	// ---- The content; must be set before the first row ----

	std::function<std::string(int row, int column)> textOf;
	std::function<bool(int row, int column)> isChecked;
	// Optional: names that the user should still change
	std::function<bool(int row, int column)> isBold;

	// ---- What the user did ----

	// Returns false to refuse the text, after telling the user why
	std::function<bool(int row, int column, const std::string& text)> onText;
	std::function<void(int row, int column, bool isChecked)> onCheck;
	std::function<void(int row, int column, int choice)> onChoice;

	// Optional: the row was dragged to a gap between two rows; 0 is above the first one
	std::function<void(int row, int gap)> onMove;
	std::function<void()> onSelected;

	// ---- Rows ----

	// Also ends typing without using the text. The selected row stays, or moves up when it is gone.
	void SetRowCount(int count);
	int RowCount() const { return fRowCount; }

	// -1 when there is none
	int Row() const { return fRow; }
	int CurrentColumn() const { return fColumn; }
	void Select(int row, int column);

	// Draws the cells again after their content changed
	void Refresh();

	// Without it nothing can be changed
	void SetEditable(bool isEditable);

	// ---- Changing a cell, as the mouse and the keyboard do ----

	// Opens the text box. What was typed already replaces the text.
	bool BeginEdit(int row, int column, const std::optional<std::string>& typed = std::nullopt);
	bool IsEditing() const { return fIsEditing; }
	CellEditor* Editor() const { return fEditor; }

	// Uses the typed text. False when the owner refused it.
	bool EndEdit();
	void CancelEdit();

	void Toggle(int row, int column);
	void Choose(int row, int column, int choice);
	void OpenMenu(int row, int column);

private:
	friend class EditTableCanvas;
	friend class EditTableHeader;

	bool LeaveEditor(int key);
	void CloseEditor();
	void MoveSelection(int rows, int columns);
	void ScrollToSelection();
	void UpdateScrollBars();
	float ColumnLeft(int column) const;
	float ContentWidth() const { return ColumnLeft(static_cast<int>(fColumns.size())); }

	std::vector<Column> fColumns;
	int fRowCount = 0;
	int fRow = -1;
	int fColumn = 0;
	bool fIsEditable = true;
	bool fIsEditing = false;

	class EditTableHeader* fHeader;
	class EditTableCanvas* fCanvas;
	BScrollView* fScrollView;
	CellEditor* fEditor;
};

} // namespace spyhop
