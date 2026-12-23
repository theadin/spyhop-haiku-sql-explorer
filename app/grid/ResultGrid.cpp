#include "app/grid/ResultGrid.h"

#include <ControlLook.h>
#include <Cursor.h>
#include <GridLayout.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <PopUpMenu.h>
#include <Region.h>
#include <ScrollBar.h>
#include <String.h>
#include <Window.h>

#include <algorithm>
#include <cmath>
#include <numeric>

#include "app/support/ClipboardText.h"
#include "app/support/Colours.h"
#include "core/grid/GridCellText.h"
#include "core/grid/GridColumnSizer.h"
#include "core/grid/GridPaste.h"
#include "core/text/NumberText.h"
#include "core/text/UtcTime.h"

namespace spyhop {

namespace {

// Space left and right of the text in a cell
constexpr float kCellPadding = 6;

// How close to the edge of a column the mouse can be to resize it
constexpr float kResizeTolerance = 4;

// Width of the arrow of a sorted column
constexpr float kSortArrowSpace = 14;

// While the mouse is dragged outside the grid, it scrolls this often (microseconds)
constexpr bigtime_t kDragScrollInterval = 60000;
constexpr uint32 kMessageDragScroll = 'gdsc';

constexpr uint32 kMessageCopyWithHeaders = 'gcph';
constexpr uint32 kMessageCopyCsv = 'gcpc';
constexpr uint32 kMessageSetNull = 'gnul';
constexpr uint32 kMessageCurrentTime = 'gnow';
constexpr uint32 kMessageDeleteRows = 'gdel';
constexpr uint32 kMessageExpand = 'gexp';

// Width of the mark beside the number of a row with edits
constexpr float kEditMarkWidth = 3;


// A scroll bar that calls a function instead of moving a view
class CallbackScrollBar : public BScrollBar {
public:
	CallbackScrollBar(const char* name, orientation direction, std::function<void(float)> onChanged)
		:
		BScrollBar(name, nullptr, 0, 0, direction),
		fOnChanged(std::move(onChanged))
	{
	}

	void ValueChanged(float value) override
	{
		BScrollBar::ValueChanged(value);
		fOnChanged(value);
	}

private:
	std::function<void(float)> fOnChanged;
};

} // namespace


// Draws the cells and handles mouse and keyboard
class GridCanvas : public BView {
public:
	explicit GridCanvas(ResultGrid& grid)
		:
		BView("grid", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE | B_FULL_UPDATE_ON_RESIZE),
		fGrid(grid)
	{
		// Every pixel is drawn once, so the view needs no background of its own that would flicker
		SetViewColor(B_TRANSPARENT_COLOR);
		SetExplicitMinSize(BSize(60, 40));
		SetExplicitPreferredSize(BSize(400, 200));
		SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));

		font_height height;
		be_plain_font->GetHeight(&height);
		fAscent = std::ceil(height.ascent);
		fRowHeight = fAscent + std::ceil(height.descent) + 7;
		fHeaderHeight = fRowHeight + 3;
	}

	float RowHeight() const { return fRowHeight; }

	// The column with the row numbers is as wide as the largest number
	float NumberWidth() const
	{
		const std::string largest = NumberText::WithThousands(std::max(fGrid.fLayout.RowCount(), 999));
		return std::ceil(be_plain_font->StringWidth(largest.c_str())) + 2 * kCellPadding;
	}

	// How many rows are completely visible
	int PageRows() const { return std::max(1, static_cast<int>((Bounds().Height() - fHeaderHeight) / fRowHeight)); }
	float CellsWidth() const { return std::max(0.0f, Bounds().Width() - NumberWidth()); }

	BRect CellFrame(int row, int column) const
	{
		const float left = NumberWidth() + static_cast<float>(fGrid.fLayout.ColumnLeft(column)) - fGrid.fLeft;
		const float top = fHeaderHeight + (row - fGrid.fTopRow) * fRowHeight;
		return BRect(left, top, left + static_cast<float>(fGrid.fLayout.ColumnWidth(column)) - 1, top + fRowHeight - 1);
	}

	BRect HeaderFrame(int column) const
	{
		BRect frame = CellFrame(fGrid.fTopRow, column);
		frame.top = 0;
		frame.bottom = fHeaderHeight - 1;
		return frame;
	}

	void Draw(BRect updateRect) override
	{
		SetFont(be_plain_font);
		const GridLayout::Span columns = fGrid.fLayout.VisibleColumns(fGrid.fLeft, CellsWidth() + 1);
		const float numberWidth = NumberWidth();
		const BRect bounds = Bounds();

		// The cells. They are kept out of the row numbers and the titles.
		BRegion cells(BRect(numberWidth, fHeaderHeight, bounds.right, bounds.bottom));
		ConstrainClippingRegion(&cells);
		const int lastRow = std::min(fGrid.fLayout.RowCount() - 1, fGrid.fTopRow + PageRows() + 1);
		for (int row = fGrid.fTopRow; row <= lastRow; row++) {
			for (int column = columns.first; column <= columns.last; column++) {
				const BRect frame = CellFrame(row, column);
				if (frame.Intersects(updateRect))
					DrawCell(row, column, frame);
			}
		}

		// What is right of the last column and below the last row
		const rgb_color background = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		SetHighColor(background);
		const float right = numberWidth + static_cast<float>(fGrid.fLayout.ContentWidth()) - fGrid.fLeft;
		const float bottom = fHeaderHeight + (lastRow + 1 - fGrid.fTopRow) * fRowHeight;
		if (right <= bounds.right)
			FillRect(BRect(right, fHeaderHeight, bounds.right, bounds.bottom));
		if (bottom <= bounds.bottom)
			FillRect(BRect(numberWidth, bottom, bounds.right, bounds.bottom));
		ConstrainClippingRegion(nullptr);

		// The row numbers
		const rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
		SetHighColor(panel);
		FillRect(BRect(0, fHeaderHeight, numberWidth - 1, bounds.bottom));
		for (int row = fGrid.fTopRow; row <= lastRow; row++)
			DrawRowNumber(row, numberWidth);

		// The titles
		SetHighColor(panel);
		FillRect(BRect(0, 0, bounds.right, fHeaderHeight - 1));
		BRegion titles(BRect(numberWidth, 0, bounds.right, fHeaderHeight - 1));
		ConstrainClippingRegion(&titles);
		for (int column = columns.first; column <= columns.last; column++)
			DrawTitle(column);
		ConstrainClippingRegion(nullptr);
		SetHighColor(tint_color(panel, B_DARKEN_2_TINT));
		StrokeLine(BPoint(0, fHeaderHeight - 1), BPoint(bounds.right, fHeaderHeight - 1));
		StrokeLine(BPoint(numberWidth - 1, 0), BPoint(numberWidth - 1, bounds.bottom));
	}

	void MouseDown(BPoint where) override
	{
		// This also ends an edit, because the text box loses the focus
		MakeFocus();
		int32 buttons = B_PRIMARY_MOUSE_BUTTON;
		int32 clicks = 1;
		if (BMessage* message = Window()->CurrentMessage()) {
			message->FindInt32("buttons", &buttons);
			message->FindInt32("clicks", &clicks);
		}
		const bool isExtending = (modifiers() & B_SHIFT_KEY) != 0;
		const bool isAdding = (modifiers() & (B_COMMAND_KEY | B_CONTROL_KEY)) != 0;
		const int column = ColumnAt(where.x);
		const int row = RowAt(where.y);

		// The titles
		if (where.y < fHeaderHeight) {
			TitlePressed(where, buttons, clicks, column);
			return;
		}

		// The right button opens the menu for what is selected, or selects the cell first
		if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
			if (row >= 0 && column >= 0 && !fGrid.fSelection.IsSelected(row, column))
				fGrid.fSelection.SelectCell(row, column);
			ShowMenu(ConvertToScreen(where));
			return;
		}
		if (row < 0)
			return;

		// A row number selects the row
		if (where.x < NumberWidth()) {
			fGrid.fSelection.SelectRow(row, isExtending, isAdding);
			fDrag = Drag::Rows;
			SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
			return;
		}
		if (column < 0)
			return;
		if (clicks == 2) {
			fGrid.fSelection.SelectCell(row, column);
			InvokeCell(row, column);
			return;
		}

		// A cell; dragging selects a block
		if (isExtending)
			fGrid.fSelection.ExtendTo(row, column, isAdding);
		else if (isAdding)
			fGrid.fSelection.ToggleCell(row, column);
		else
			fGrid.fSelection.SelectCell(row, column);
		fDrag = Drag::Cells;
		SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
	}

	void MouseMoved(BPoint where, uint32, const BMessage*) override
	{
		if (fDrag == Drag::ColumnEdge) {
			const double left = NumberWidth() + fGrid.fLayout.ColumnLeft(fDragColumn) - fGrid.fLeft;
			fGrid.SetColumnWidth(fDragColumn, where.x - left);
			fGrid.UpdateScrollBars();
			Invalidate();
			return;
		}
		if (fDrag != Drag::None) {
			DragTo(where);
			return;
		}

		// Show that an edge can be dragged
		const bool isOnEdge = where.y < fHeaderHeight && EdgeAt(where) >= 0;
		static const BCursor kResizeCursor(B_CURSOR_ID_RESIZE_EAST_WEST);
		SetViewCursor(isOnEdge ? &kResizeCursor : B_CURSOR_SYSTEM_DEFAULT);
	}

	void MouseUp(BPoint) override
	{
		fDrag = Drag::None;
		fDragScroll.reset();
	}

	void KeyDown(const char* bytes, int32 count) override
	{
		// Shift extends the selection; Control or Command goes to the end of the table
		GridSelection& selection = fGrid.fSelection;
		const bool isExtending = (modifiers() & B_SHIFT_KEY) != 0;
		const bool isFar = (modifiers() & (B_COMMAND_KEY | B_CONTROL_KEY)) != 0;
		const int lastRow = selection.RowCount() - 1;
		const int lastColumn = selection.ColumnCount() - 1;
		const GridCell active = selection.Active().value_or(GridCell{});
		switch (bytes[0]) {
			case B_UP_ARROW:
				isFar ? selection.MoveTo(0, active.column, isExtending) : selection.Move(-1, 0, isExtending);
				break;
			case B_DOWN_ARROW:
				isFar ? selection.MoveTo(lastRow, active.column, isExtending) : selection.Move(1, 0, isExtending);
				break;
			case B_LEFT_ARROW:
				isFar ? selection.MoveTo(active.row, 0, isExtending) : selection.Move(0, -1, isExtending);
				break;
			case B_RIGHT_ARROW:
				isFar ? selection.MoveTo(active.row, lastColumn, isExtending) : selection.Move(0, 1, isExtending);
				break;
			case B_PAGE_UP:
				selection.Move(-PageRows(), 0, isExtending);
				break;
			case B_PAGE_DOWN:
				selection.Move(PageRows(), 0, isExtending);
				break;
			case B_HOME:
				selection.MoveTo(isFar ? 0 : active.row, 0, isExtending);
				break;
			case B_END:
				selection.MoveTo(isFar ? lastRow : active.row, lastColumn, isExtending);
				break;
			case B_ENTER:
				if (selection.Active())
					InvokeCell(active.row, active.column);
				return;

			case B_FUNCTION_KEY: {
				int32 key = 0;
				const BMessage* message = Window()->CurrentMessage();
				if (message != nullptr && message->FindInt32("key", &key) == B_OK && key == B_F2_KEY && selection.Active())
					fGrid.BeginEdit(active.row, active.column);
				else
					BView::KeyDown(bytes, count);
				return;
			}

			default: {
				// Typing on a cell replaces its value, like in a spreadsheet
				const bool isCharacter = static_cast<unsigned char>(bytes[0]) >= B_SPACE && bytes[0] != B_DELETE;
				if (!isCharacter || isFar || !selection.Active()
					|| !fGrid.BeginEdit(active.row, active.column, std::string(bytes, count))) {
					BView::KeyDown(bytes, count);
				}
				return;
			}
		}
		fGrid.ScrollToActiveCell();
	}

	void MessageReceived(BMessage* message) override
	{
		switch (message->what) {
			case B_COPY:
				fGrid.Copy();
				break;
			case kMessageCopyWithHeaders:
				fGrid.Copy(true);
				break;
			case kMessageCopyCsv:
				fGrid.Copy(true, GridClipboard::Format::Csv);
				break;
			case B_SELECT_ALL:
				fGrid.SelectAll();
				break;
			case B_PASTE:
				fGrid.PasteText(TextFromClipboard());
				break;
			case kMessageSetNull:
				fGrid.SetSelectedToNull();
				break;
			case kMessageCurrentTime:
				fGrid.EnterCurrentTime();
				break;
			case kMessageDeleteRows:
				fGrid.DeleteSelectedRows();
				break;
			case kMessageExpand:
				if (const std::optional<GridCell> active = fGrid.fSelection.Active())
					fGrid.onCellInvoked(active->row, active->column);
				break;
			case B_COLORS_UPDATED:
				Invalidate();
				break;

			case B_MOUSE_WHEEL_CHANGED: {
				// With Shift the wheel moves sideways
				float deltaX = 0;
				float deltaY = 0;
				message->FindFloat("be:wheel_delta_x", &deltaX);
				message->FindFloat("be:wheel_delta_y", &deltaY);
				if ((modifiers() & B_SHIFT_KEY) != 0)
					std::swap(deltaX, deltaY);
				fGrid.fRowBar->SetValue(fGrid.fRowBar->Value() + deltaY * 3);
				fGrid.fColumnBar->SetValue(fGrid.fColumnBar->Value() + deltaX * 40);
				break;
			}

			case kMessageDragScroll: {
				BPoint where;
				uint32 buttons;
				GetMouse(&where, &buttons, false);
				if (buttons == 0)
					MouseUp(where);
				else
					DragTo(where);
				break;
			}

			default:
				BView::MessageReceived(message);
				break;
		}
	}

	void FrameResized(float, float) override { fGrid.UpdateScrollBars(); }

	void MakeFocus(bool isFocused = true) override
	{
		BView::MakeFocus(isFocused);
		Invalidate();
	}

private:
	enum class Drag {
		None,
		Cells,
		Rows,
		ColumnEdge
	};

	void InvokeCell(int row, int column)
	{
		if (!fGrid.BeginEdit(row, column) && fGrid.onCellInvoked)
			fGrid.onCellInvoked(row, column);
	}

	int ColumnAt(float x) const
	{
		return x < NumberWidth() ? -1 : fGrid.fLayout.ColumnAt(x - NumberWidth() + fGrid.fLeft);
	}

	int RowAt(float y) const
	{
		if (y < fHeaderHeight)
			return -1;
		const int row = fGrid.fTopRow + static_cast<int>((y - fHeaderHeight) / fRowHeight);
		return row < fGrid.fLayout.RowCount() ? row : -1;
	}

	int EdgeAt(BPoint where) const
	{
		return fGrid.fLayout.ResizeEdgeColumn(where.x - NumberWidth() + fGrid.fLeft, kResizeTolerance);
	}

	void TitlePressed(BPoint where, int32 buttons, int32 clicks, int column)
	{
		// The edge between two columns
		const int edge = EdgeAt(where);
		if (edge >= 0 && (buttons & B_PRIMARY_MOUSE_BUTTON) != 0) {
			if (clicks == 2) {
				fGrid.FitColumn(edge);
				return;
			}
			fDrag = Drag::ColumnEdge;
			fDragColumn = edge;
			SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
			return;
		}

		// The corner selects everything
		if (where.x < NumberWidth()) {
			fGrid.SelectAll();
			return;
		}
		if (column < 0)
			return;
		if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0)
			ShowTitleMenu(column, ConvertToScreen(where));
		else
			fGrid.ToggleSort(column);
	}

	void DragTo(BPoint where)
	{
		// Outside the cells the grid scrolls, and goes on while the mouse stays there
		const BRect bounds = Bounds();
		const BRect cells(NumberWidth(), fHeaderHeight, bounds.right, bounds.bottom);
		if (cells.Contains(where) || (fDrag == Drag::Rows && where.y >= cells.top && where.y <= cells.bottom)) {
			fDragScroll.reset();
		} else {
			if (where.y < cells.top)
				fGrid.fRowBar->SetValue(fGrid.fRowBar->Value() - 1);
			else if (where.y > cells.bottom)
				fGrid.fRowBar->SetValue(fGrid.fRowBar->Value() + 1);
			if (fDrag == Drag::Cells && where.x < cells.left)
				fGrid.fColumnBar->SetValue(fGrid.fColumnBar->Value() - 20);
			else if (fDrag == Drag::Cells && where.x > cells.right)
				fGrid.fColumnBar->SetValue(fGrid.fColumnBar->Value() + 20);
			if (fDragScroll == nullptr) {
				const BMessage tick(kMessageDragScroll);
				fDragScroll = std::make_unique<BMessageRunner>(BMessenger(this), &tick, kDragScrollInterval);
			}
		}

		// The nearest cell
		where.ConstrainTo(cells);
		int row = RowAt(where.y);
		if (row < 0)
			row = fGrid.fLayout.RowCount() - 1;
		if (fDrag == Drag::Rows) {
			fGrid.fSelection.SelectRow(row, true);
			return;
		}
		int column = ColumnAt(where.x);
		if (column < 0)
			column = fGrid.fLayout.ColumnCount() - 1;
		fGrid.fSelection.ExtendTo(row, column, (modifiers() & (B_COMMAND_KEY | B_CONTROL_KEY)) != 0);
	}

	void ShowMenu(BPoint screenWhere)
	{
		BPopUpMenu* menu = new BPopUpMenu("cells", false, false);
		menu->AddItem(new BMenuItem("Copy", new BMessage(B_COPY), 'C'));
		menu->AddItem(new BMenuItem("Copy with column names", new BMessage(kMessageCopyWithHeaders)));
		menu->AddItem(new BMenuItem("Copy as CSV", new BMessage(kMessageCopyCsv)));
		if (fGrid.onCellInvoked) {
			menu->AddSeparatorItem();
			menu->AddItem(new BMenuItem("Expand…", new BMessage(kMessageExpand)));
		}

		// Editing
		if (fGrid.fEdits.Plan().IsEditable()) {
			menu->AddSeparatorItem();
			menu->AddItem(new BMenuItem("Paste", new BMessage(B_PASTE), 'V'));
			menu->AddItem(new BMenuItem("Set to NULL", new BMessage(kMessageSetNull)));
			if (const std::optional<GridCell>& active = fGrid.fSelection.Active()) {
				const auto label = GridPaste::CurrentTimeLabel(fGrid.Column(active->column).typeName);
				if (label && fGrid.CanEdit(active->row, active->column))
					menu->AddItem(new BMenuItem(label->c_str(), new BMessage(kMessageCurrentTime)));
			}
			menu->AddItem(new BMenuItem("Delete selected rows", new BMessage(kMessageDeleteRows)));
		}
		for (int32 i = 0; i < menu->CountItems(); i++)
			menu->ItemAt(i)->SetEnabled(fGrid.fSelection.HasSelection());
		menu->AddSeparatorItem();
		menu->AddItem(new BMenuItem("Select all", new BMessage(B_SELECT_ALL), 'A'));
		menu->SetTargetForItems(this);
		menu->SetAsyncAutoDestruct(true);
		menu->Go(screenWhere, true, true, true);
	}

	void ShowTitleMenu(int column, BPoint screenWhere)
	{
		BPopUpMenu menu("title", false, false);
		BMenuItem* copyName = new BMenuItem("Copy column name", nullptr);
		BMenuItem* fit = new BMenuItem("Fit column to its content", nullptr);
		menu.AddItem(copyName);
		menu.AddItem(fit);
		const BMenuItem* chosen = menu.Go(screenWhere);
		if (chosen == copyName)
			CopyToClipboard(fGrid.Column(column).name);
		else if (chosen == fit)
			fGrid.FitColumn(column);
	}

	void DrawCell(int row, int column, BRect frame)
	{
		// Every second row is a little darker, and selected cells have the colour of a selected list item. The current
		// match is always selected too, and has its own colour.
		const int dataColumn = fGrid.DataColumn(column);
		const bool isCurrentMatch = fGrid.fFind.Current() == GridCell{ row, dataColumn };
		const bool isSelected = !isCurrentMatch && fGrid.fSelection.IsSelected(row, column);
		const rgb_color document = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		const int dataRow = fGrid.DataRow(row);
		const ResultEdits::RowState state = fGrid.fEdits.StateOf(dataRow);
		rgb_color background = row % 2 == 1 ? mix_color(document, ui_color(B_DOCUMENT_TEXT_COLOR), 8) : document;
		if (isCurrentMatch)
			background = Colours::FoundCurrent();
		else if (isSelected)
			background = ui_color(B_LIST_SELECTED_BACKGROUND_COLOR);
		else if (fGrid.fFind.IsMatch({ row, dataColumn }))
			background = Colours::Found();
		else if (state == ResultEdits::RowState::Added)
			background = Colours::Added();
		else if (state == ResultEdits::RowState::Deleted)
			background = Colours::Deleted();
		else if (fGrid.fEdits.IsCellChanged(dataRow, dataColumn))
			background = Colours::Modified();
		SetHighColor(background);
		SetLowColor(background);
		FillRect(frame);
		SetHighColor(Colours::GridLine());
		StrokeLine(frame.LeftBottom(), frame.RightBottom());
		StrokeLine(frame.RightTop(), frame.RightBottom());

		// The value: NULL and binary data dimmed, numbers at the right
		const ResultColumn& info = fGrid.Column(column);
		const CellValue value = fGrid.Value(row, column);
		const rgb_color textColour = ui_color(isSelected ? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_DOCUMENT_TEXT_COLOR);
		SetHighColor(!value || info.kind == ValueKind::Binary ? mix_color(background, textColour, 135) : textColour);
		DrawText(GridCellText::DisplayText(value, info), frame, info.kind == ValueKind::Number && value);

		// The rows that will be deleted are crossed out
		if (state == ResultEdits::RowState::Deleted) {
			const float middle = std::floor((frame.top + frame.bottom) / 2);
			StrokeLine(BPoint(frame.left, middle), BPoint(frame.right - 1, middle));
		}

		// The cell the keyboard moves from, and the frame around the text box
		if (fGrid.fSelection.Active() == GridCell{ row, column } && (IsFocus() || fGrid.IsEditing())) {
			SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
			StrokeRect(BRect(frame.left, frame.top, frame.right - 1, frame.bottom - 1));
		}
	}

	void DrawText(const std::string& text, BRect frame, bool isRightAligned)
	{
		// Text that cannot fit is cut roughly first, because measuring a long text takes time
		const float width = frame.Width() - 2 * kCellPadding;
		BString shown(CutText(text, static_cast<size_t>(std::max(16.0f, width * 2))).c_str());
		if (StringWidth(shown.String()) > width)
			TruncateString(&shown, B_TRUNCATE_END, width);
		const float x = isRightAligned ? frame.right - kCellPadding - StringWidth(shown.String())
			: frame.left + kCellPadding;
		DrawString(shown.String(), BPoint(std::floor(x), frame.top + 3 + fAscent));
	}

	void DrawRowNumber(int row, float width)
	{
		// The numbers of rows with selected cells are darker
		const float top = fHeaderHeight + (row - fGrid.fTopRow) * fRowHeight;
		const rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
		const bool isFull = fGrid.fSelection.IsRowFullySelected(row);
		if (isFull) {
			SetHighColor(ui_color(B_LIST_SELECTED_BACKGROUND_COLOR));
			FillRect(BRect(0, top, width - 1, top + fRowHeight - 1));
		}
		SetLowColor(isFull ? ui_color(B_LIST_SELECTED_BACKGROUND_COLOR) : panel);
		SetHighColor(isFull ? ui_color(B_LIST_SELECTED_ITEM_TEXT_COLOR)
			: mix_color(panel, ui_color(B_PANEL_TEXT_COLOR), 170));
		const std::string number = NumberText::WithThousands(row + 1);
		DrawString(number.c_str(),
			BPoint(std::floor(width - kCellPadding - StringWidth(number.c_str())), top + 3 + fAscent));

		// A row with edits has a mark, which can also be seen when its cells are selected
		const ResultEdits::RowState state = fGrid.fEdits.StateOf(fGrid.DataRow(row));
		if (state != ResultEdits::RowState::Unchanged) {
			SetHighColor(state == ResultEdits::RowState::Added ? make_color(40, 170, 70)
				: state == ResultEdits::RowState::Deleted ? make_color(215, 50, 50) : make_color(235, 155, 0));
			FillRect(BRect(0, top, kEditMarkWidth - 1, top + fRowHeight - 2));
		}
	}

	void DrawTitle(int column)
	{
		const BRect frame = HeaderFrame(column);
		const int dataColumn = fGrid.DataColumn(column);
		rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
		const rgb_color textColour = ui_color(B_PANEL_TEXT_COLOR);

		// The columns that match the filter stand out
		if (fGrid.fFilter.IsHighlighted(dataColumn)) {
			panel = mix_color(panel, dataColumn == fGrid.fFilter.Current() ? Colours::FoundCurrent() : Colours::Found(), 200);
			SetHighColor(panel);
			FillRect(frame);
		}
		SetLowColor(panel);
		SetHighColor(tint_color(panel, B_DARKEN_1_TINT));
		StrokeLine(frame.RightTop(), frame.RightBottom());

		// The name in bold, then the type while there is room
		const ResultColumn& info = fGrid.Column(column);
		float right = frame.right - kCellPadding;
		if (dataColumn == fGrid.fSortedColumn)
			right -= kSortArrowSpace;
		const float baseline = frame.top + 5 + fAscent;
		BFont nameFont(be_bold_font);

		// In an editable result the columns that cannot be written are in italics
		const EditableResult& plan = fGrid.fEdits.Plan();
		if (plan.IsEditable() && !plan.targetColumns[dataColumn])
			nameFont.SetFace(B_BOLD_FACE | B_ITALIC_FACE);
		SetFont(&nameFont);
		SetHighColor(textColour);
		BString name(info.name.c_str());
		TruncateString(&name, B_TRUNCATE_END, std::max(0.0f, right - frame.left - kCellPadding));
		DrawString(name.String(), BPoint(frame.left + kCellPadding, baseline));
		const float typeLeft = frame.left + kCellPadding + StringWidth(name.String()) + kCellPadding;
		SetFont(be_plain_font);
		const std::string type = GridColumnSizer::HeaderTypeText(info.typeName);
		if (typeLeft + StringWidth(type.c_str()) <= right) {
			SetHighColor(mix_color(panel, textColour, 130));
			DrawString(type.c_str(), BPoint(typeLeft, baseline));
		}

		// The direction of the sorting
		if (dataColumn == fGrid.fSortedColumn) {
			BRect arrow(right + 3, frame.top + 6, right + kSortArrowSpace, frame.bottom - 6);
			be_control_look->DrawArrowShape(this, arrow, arrow, panel,
				fGrid.fIsDescending ? BControlLook::B_DOWN_ARROW : BControlLook::B_UP_ARROW, 0, B_DARKEN_4_TINT);
		}
	}

	ResultGrid& fGrid;
	float fAscent;
	float fRowHeight;
	float fHeaderHeight;
	Drag fDrag = Drag::None;
	int fDragColumn = -1;
	std::unique_ptr<BMessageRunner> fDragScroll;
};


// #pragma mark - ResultGrid


ResultGrid::ResultGrid(std::shared_ptr<ResultSet> result)
	:
	BGridView("result grid", 0, 0),
	fEdits(std::move(result)),
	fFilter(fEdits.Columns()),
	fCanvas(new GridCanvas(*this)),
	fEditor(new CellEditor())
{
	fEditor->onLeave = [this](CellEditor::Leave leave) { return LeaveEditor(leave); };
	fEditor->onFocusLost = [this] { EndEdit(); };
	fCanvas->AddChild(fEditor);
	fEditor->Hide();

	// The text box does not move with the cells, so scrolling ends an edit
	fRowBar = new CallbackScrollBar("rows", B_VERTICAL, [this](float value) {
		EndEdit();
		fTopRow = static_cast<int>(std::lround(value));
		fCanvas->Invalidate();
	});
	fColumnBar = new CallbackScrollBar("columns", B_HORIZONTAL, [this](float value) {
		EndEdit();
		fLeft = std::round(value);
		fCanvas->Invalidate();
	});
	GridLayout()->AddView(fCanvas, 0, 0);
	GridLayout()->AddView(fRowBar, 1, 0);
	GridLayout()->AddView(fColumnBar, 0, 1);

	fLayout.SetRowHeight(fCanvas->RowHeight());
	fShown.resize(fEdits.Columns().size());
	std::iota(fShown.begin(), fShown.end(), 0);
	fFind.onMoved = [this] { FindMoved(); };
	fSelection.Reset(0, CountColumns());
	fSelection.SetChangeHandler([this] {
		fCanvas->Invalidate();
		if (onSelectionChanged)
			onSelectionChanged();
	});

	// Wide enough for the titles until rows arrive
	SizeColumns();
	Update();
}


BView*
ResultGrid::Canvas() const
{
	return fCanvas;
}


void
ResultGrid::Update()
{
	const int rowCount = fEdits.RowCount();
	const int oldRowCount = fLayout.RowCount();
	if (rowCount == oldRowCount)
		return;
	fLayout.SetRowCount(rowCount);
	fSelection.Resize(rowCount, fLayout.ColumnCount());

	// Once, so columns do not move under the user's mouse
	if (!fHasColumnWidths) {
		fHasColumnWidths = true;
		SizeColumns();
	}
	UpdateScrollBars();
	SearchAgain(std::min(oldRowCount, rowCount));
	fCanvas->Invalidate();
}


void
ResultGrid::SetComplete()
{
	fIsComplete = true;
	Update();
}


std::vector<int>
ResultGrid::DataRows() const
{
	std::vector<int> rows(fEdits.RowCount());
	for (size_t row = 0; row < rows.size(); row++)
		rows[row] = DataRow(static_cast<int>(row));
	return rows;
}


std::string
ResultGrid::DisplayText(int row, int column) const
{
	return GridCellText::DisplayText(Value(row, column), Column(column));
}


void
ResultGrid::Copy(bool withHeaders, GridClipboard::Format format)
{
	if (!fSelection.HasSelection())
		return;
	const auto cellText = [this](int row, int column) {
		return GridCellText::ClipboardText(Value(row, column), Column(column));
	};
	const auto columnName = [this](int column) { return Column(column).name; };
	CopyToClipboard(GridClipboard::BuildSelection(fSelection, cellText, columnName, withHeaders, format));
}


void
ResultGrid::ToggleSort(int column)
{
	// Rows that arrive later would end up in the wrong place
	if (!fIsComplete)
		return;
	EndEdit();

	const int dataColumn = DataColumn(column);
	if (dataColumn != fSortedColumn) {
		fSortedColumn = dataColumn;
		fIsDescending = false;
	} else if (!fIsDescending) {
		fIsDescending = true;
	} else {
		fSortedColumn = -1;
		fIsDescending = false;
	}

	ApplySort();
	fSelection.Reset(fLayout.RowCount(), fLayout.ColumnCount());
	SearchAgain();
	fCanvas->Invalidate();
}


void
ResultGrid::ApplySort()
{
	if (fSortedColumn < 0) {
		fOrder.clear();
	} else {
		fOrder = GridCellText::SortedRows(fLayout.RowCount(),
			[this](int row) { return fEdits.Cell(row, fSortedColumn); }, fEdits.Columns()[fSortedColumn],
			fIsDescending);
	}
}


// #pragma mark - Columns


int
ResultGrid::ScreenColumn(int dataColumn) const
{
	const auto found = std::lower_bound(fShown.begin(), fShown.end(), dataColumn);
	return found != fShown.end() && *found == dataColumn ? static_cast<int>(found - fShown.begin()) : -1;
}


void
ResultGrid::SetFilter(const std::string& text, bool isOnlyMatching)
{
	EndEdit();
	fFilter.SetText(text);
	fFilter.SetOnlyMatching(isOnlyMatching);
	ShowColumns();
	if (fFilter.Current() >= 0)
		ScrollToColumn(fFilter.Current());
}


void
ResultGrid::StepFilter(bool isForward)
{
	fFilter.Step(isForward);
	if (fFilter.Current() >= 0)
		ScrollToColumn(fFilter.Current());
	fCanvas->Invalidate();
}


void
ResultGrid::ShowColumns()
{
	std::vector<int> all(fEdits.Columns().size());
	std::iota(all.begin(), all.end(), 0);
	std::vector<int> shown = fFilter.ShownColumns().value_or(all);
	if (shown == fShown) {
		fCanvas->Invalidate();
		return;
	}

	// The selected cell stays selected while its column is there
	std::optional<GridCell> active = fSelection.Active();
	if (active)
		active->column = DataColumn(active->column);
	fShown = std::move(shown);
	std::vector<double> widths;
	for (const int column : fShown)
		widths.push_back(fWidths[column]);
	fLayout.SetColumnWidths(widths);
	fSelection.Reset(fLayout.RowCount(), CountColumns());
	fColumnBar->SetValue(0);
	UpdateScrollBars();
	if (active && ScreenColumn(active->column) >= 0) {
		fSelection.SelectCell(active->row, ScreenColumn(active->column));
		ScrollToColumn(ScreenColumn(active->column));
	}
	SearchAgain();
	fCanvas->Invalidate();
}


void
ResultGrid::SetColumnWidth(int column, double width)
{
	fLayout.SetColumnWidth(column, width);
	fWidths[DataColumn(column)] = fLayout.ColumnWidth(column);
}


// #pragma mark - Finding text


void
ResultGrid::OpenFind()
{
	EndEdit();
	std::optional<GridCell> start = fSelection.Active();
	if (start)
		start->column = DataColumn(start->column);
	SearchAgain();
	fFind.Open(start);
}


void
ResultGrid::SearchAgain(int firstChangedRow)
{
	fFind.Update({ fLayout.RowCount(), [this](int row) { return DataRow(row); },
		[this](int row, int column) { return fEdits.Cell(DataRow(row), column); }, fShown, fEdits.Columns() }, firstChangedRow);
	if (fFind.IsOpen() && onFindChanged)
		onFindChanged();
}


void
ResultGrid::FindMoved()
{
	// The current match is the selected cell, so it can be copied
	if (const std::optional<GridCell> current = fFind.Current()) {
		fSelection.SelectCell(current->row, ScreenColumn(current->column));
		ScrollToActiveCell();
	}
	fCanvas->Invalidate();
	if (onFindChanged)
		onFindChanged();
}


// #pragma mark - Editing


void
ResultGrid::SetPlan(EditableResult plan)
{
	EndEdit();
	fEdits.SetPlan(std::move(plan));
	fCanvas->Invalidate();
}


void
ResultGrid::SetLocked(bool isLocked)
{
	EndEdit();
	fIsLocked = isLocked;
}


BTextView*
ResultGrid::Editor() const
{
	return fEditor;
}


bool
ResultGrid::CanEdit(int row, int column) const
{
	return !fIsLocked && row >= 0 && row < fLayout.RowCount() && column >= 0 && column < CountColumns()
		&& fEdits.IsCellEditable(DataRow(row), DataColumn(column));
}


bool
ResultGrid::BeginEdit(int row, int column, const std::optional<std::string>& typed)
{
	EndEdit();
	if (!CanEdit(row, column))
		return false;
	if (fSelection.Active() != GridCell{ row, column } || fSelection.SelectedCellCount() != 1)
		fSelection.SelectCell(row, column);
	ScrollToActiveCell();

	// The text box lies inside the frame of the cell, and not beyond the grid
	BRect frame = fCanvas->CellFrame(row, column).InsetByCopy(1, 1);
	frame.right = std::min(frame.right - 1, fCanvas->Bounds().right);
	fStartText = CellInput::EditText(Value(row, column), Column(column));
	fEditor->Open(frame, typed.value_or(fStartText), !typed);
	fEditedCell = GridCell{ row, column };
	fEditor->Show();
	fEditor->MakeFocus();
	fCanvas->Invalidate();
	return true;
}


void
ResultGrid::EndEdit(bool keepsText)
{
	if (!fEditedCell)
		return;

	// The cell is forgotten first, because hiding the text box takes its focus, which ends up here again
	const GridCell cell = *fEditedCell;
	const std::string text = fEditor->Content();
	fEditedCell.reset();
	if (fEditor->IsFocus())
		fCanvas->MakeFocus();
	fEditor->Hide();
	fCanvas->Invalidate();

	// A cell that was only opened is not edited. NULL and an empty text look the same here, so NULL stays too.
	if (keepsText && text != fStartText) {
		SetCellText(cell.row, cell.column, text);
		Edited();
	}
}


bool
ResultGrid::LeaveEditor(CellEditor::Leave leave)
{
	using Leave = CellEditor::Leave;
	const GridCell cell = *fEditedCell;
	switch (leave) {
		case Leave::Cancel:
			EndEdit(false);
			return true;

		// Enter and Tab end the edit and move on
		case Leave::NextRow:
		case Leave::PreviousRow:
			EndEdit();
			fSelection.Move(leave == Leave::NextRow ? 1 : -1, 0, false);
			ScrollToActiveCell();
			return true;
		case Leave::NextColumn:
		case Leave::PreviousColumn:
			EndEdit();
			fSelection.Move(0, leave == Leave::NextColumn ? 1 : -1, false);
			ScrollToActiveCell();
			return true;

		// The arrow keys go on editing in the next cell. When there is none, the text box keeps the key.
		case Leave::Up:
		case Leave::Down: {
			const int step = leave == Leave::Down ? 1 : -1;
			for (int row = cell.row + step; row >= 0 && row < fLayout.RowCount(); row += step) {
				if (CanEdit(row, cell.column))
					return BeginEdit(row, cell.column);
			}
			return true;
		}
		case Leave::Left:
		case Leave::Right: {
			const int step = leave == Leave::Right ? 1 : -1;
			for (int column = cell.column + step; column >= 0 && column < fLayout.ColumnCount(); column += step) {
				if (CanEdit(cell.row, column))
					return BeginEdit(cell.row, column);
			}
			return false;
		}
	}
	return false;
}


void
ResultGrid::SetCellText(int row, int column, const std::string& text)
{
	if (!CanEdit(row, column))
		return;
	const std::optional<std::string> problem = fEdits.SetText(DataRow(row), DataColumn(column), text);
	if (problem && onValueRefused)
		onValueRefused(*problem);
}


void
ResultGrid::SetText(int row, int column, const std::string& text)
{
	EndEdit();
	SetCellText(row, column, text);
	Edited();
}


void
ResultGrid::Edited()
{
	SearchAgain();
	fCanvas->Invalidate();
	if (onEdited)
		onEdited();
}


void
ResultGrid::RowsChanged()
{
	// New rows are at the end, also in a sorted grid. Those that were read keep their order.
	if (!fOrder.empty()) {
		const int readCount = fEdits.Result()->RowCount();
		std::erase_if(fOrder, [&](int row) { return row >= readCount; });
		for (int row = readCount; row < fEdits.RowCount(); row++)
			fOrder.push_back(row);
	}
	Update();
	Edited();
}


void
ResultGrid::AddRow()
{
	EndEdit();
	if (fIsLocked || !fEdits.Plan().IsEditable())
		return;
	const int row = fEdits.AddRow();
	RowsChanged();

	// Start typing in the first column that can be edited
	int column = 0;
	while (column < fLayout.ColumnCount() - 1 && !CanEdit(row, column))
		column++;
	fSelection.SelectCell(row, column);
	ScrollToActiveCell();
	fCanvas->MakeFocus();
}


void
ResultGrid::DeleteSelectedRows()
{
	EndEdit();
	if (fIsLocked)
		return;
	std::vector<int> rows = fSelection.SelectedRows();
	for (int& row : rows)
		row = DataRow(row);
	fEdits.DeleteRows(rows);
	RowsChanged();
}


void
ResultGrid::SetSelectedToNull()
{
	EndEdit();
	for (const int row : fSelection.SelectedRows()) {
		for (const int column : fSelection.SelectedColumns()) {
			if (fSelection.IsSelected(row, column) && CanEdit(row, column))
				fEdits.SetNull(DataRow(row), DataColumn(column));
		}
	}
	Edited();
}


void
ResultGrid::PasteText(const std::string& text)
{
	EndEdit();
	if (text.empty() || !fSelection.HasSelection())
		return;

	// A single selected cell gets the text as it is, with its line breaks and tabs
	const std::vector<std::vector<std::string>> block = GridPaste::Split(text);
	const bool isOneCell = fSelection.SelectedCellCount() == 1;
	const bool isOneValue = block.size() == 1 && block[0].size() == 1;
	const std::vector<int> rows = fSelection.SelectedRows();
	const std::vector<int> columns = fSelection.SelectedColumns();
	if (isOneCell || isOneValue) {
		for (const int row : rows) {
			for (const int column : columns) {
				if (fSelection.IsSelected(row, column))
					SetCellText(row, column, isOneCell ? text : block[0][0]);
			}
		}
	} else {
		for (size_t row = 0; row < block.size(); row++) {
			for (size_t column = 0; column < block[row].size(); column++) {
				SetCellText(rows.front() + static_cast<int>(row), columns.front() + static_cast<int>(column),
					block[row][column]);
			}
		}
	}
	Edited();
}


void
ResultGrid::EnterCurrentTime()
{
	EndEdit();
	if (!fSelection.Active())
		return;
	const GridCell active = *fSelection.Active();
	SetCellText(active.row, active.column, GridPaste::CurrentTimeText(Column(active.column).typeName,
		UtcTime::ToText(std::chrono::system_clock::now())));
	Edited();
}


void
ResultGrid::DiscardEdits()
{
	EndEdit(false);
	fEdits.Revert();
	RowsChanged();
}


void
ResultGrid::AcceptEdits(const std::string& readOnlyReason)
{
	EndEdit();
	fEdits.Accept(readOnlyReason);
	Edited();
}


ResultGrid::Place
ResultGrid::CurrentPlace() const
{
	std::optional<GridCell> active = fSelection.Active();
	if (active)
		active->column = DataColumn(active->column);
	return { fTopRow, fSortedColumn, fIsDescending, active };
}


void
ResultGrid::ReturnTo(const Place& place)
{
	if (place.sortedColumn >= 0 && place.sortedColumn < fEdits.Result()->ColumnCount() && fIsComplete) {
		fSortedColumn = place.sortedColumn;
		fIsDescending = place.isDescending;
		ApplySort();
		SearchAgain();
	}
	if (place.active)
		fSelection.SelectCell(place.active->row, ScreenColumn(place.active->column));
	fRowBar->SetValue(static_cast<float>(place.topRow));
	fCanvas->Invalidate();
}


double
ResultGrid::MeasureText(const std::string& text, bool isHeader) const
{
	return std::ceil((isHeader ? be_bold_font : be_plain_font)->StringWidth(text.c_str()));
}


void
ResultGrid::SizeColumns()
{
	const auto measure = [this](const std::string& text, GridColumnSizer::TextKind kind) {
		return MeasureText(text, kind == GridColumnSizer::TextKind::Header);
	};
	const int sampleCount = std::min(fLayout.RowCount(), GridColumnSizer::kSampleRowCount);
	fWidths.clear();
	for (int column = 0; column < fEdits.Result()->ColumnCount(); column++) {
		std::vector<CellValue> values;
		for (int row = 0; row < sampleCount; row++)
			values.push_back(fEdits.Cell(row, column));
		fWidths.push_back(GridColumnSizer::Size(fEdits.Columns()[column], values, measure));
	}

	// Some can be hidden already
	std::vector<double> widths;
	for (const int column : fShown)
		widths.push_back(fWidths[column]);
	fLayout.SetColumnWidths(widths);
}


void
ResultGrid::FitColumn(int column)
{
	// The first rows and the ones on screen
	const auto measure = [this](const std::string& text, GridColumnSizer::TextKind kind) {
		return MeasureText(text, kind == GridColumnSizer::TextKind::Header);
	};
	std::vector<CellValue> values;
	for (int row = 0; row < std::min(fLayout.RowCount(), GridColumnSizer::kSampleRowCount); row++)
		values.push_back(Value(row, column));
	for (int row = fTopRow; row < std::min(fLayout.RowCount(), fTopRow + fCanvas->PageRows() + 1); row++)
		values.push_back(Value(row, column));
	SetColumnWidth(column, GridColumnSizer::Size(Column(column), values, measure,
		spyhop::GridLayout::kMaxResizedColumnWidth, GridCellText::kMaxDisplayLength));
	UpdateScrollBars();
	fCanvas->Invalidate();
}


void
ResultGrid::UpdateScrollBars()
{
	// Rows
	const int page = fCanvas->PageRows();
	const int maxTop = std::max(0, fLayout.RowCount() - page);
	fRowBar->SetRange(0, static_cast<float>(maxTop));
	fRowBar->SetProportion(fLayout.RowCount() > 0 ? std::min(1.0f, static_cast<float>(page) / fLayout.RowCount()) : 1);
	fRowBar->SetSteps(1, static_cast<float>(std::max(1, page - 1)));

	// Columns
	const float width = fCanvas->CellsWidth();
	const float contentWidth = static_cast<float>(fLayout.ContentWidth());
	fColumnBar->SetRange(0, std::max(0.0f, std::ceil(contentWidth - width)));
	fColumnBar->SetProportion(contentWidth > 0 ? std::min(1.0f, width / contentWidth) : 1);
	fColumnBar->SetSteps(20, std::max(20.0f, width - 40));
}


void
ResultGrid::ScrollToActiveCell()
{
	if (!fSelection.Active())
		return;
	const GridCell active = *fSelection.Active();
	const int page = fCanvas->PageRows();
	if (active.row < fTopRow)
		fRowBar->SetValue(static_cast<float>(active.row));
	else if (active.row >= fTopRow + page)
		fRowBar->SetValue(static_cast<float>(active.row - page + 1));
	ScrollToColumn(active.column);
}


void
ResultGrid::ScrollToColumn(int column)
{
	const float left = static_cast<float>(fLayout.ColumnLeft(column));
	const float right = left + static_cast<float>(fLayout.ColumnWidth(column));
	if (left < fLeft)
		fColumnBar->SetValue(left);
	else if (right > fLeft + fCanvas->CellsWidth())
		fColumnBar->SetValue(std::min(left, right - fCanvas->CellsWidth()));
}


void
ResultGrid::MakeFocus(bool isFocused)
{
	fCanvas->MakeFocus(isFocused);
}


void
ResultGrid::FrameResized(float width, float height)
{
	BGridView::FrameResized(width, height);
	EndEdit();
	UpdateScrollBars();
}

} // namespace spyhop
