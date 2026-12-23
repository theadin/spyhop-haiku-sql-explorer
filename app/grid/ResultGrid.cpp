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

#include "app/support/ClipboardText.h"
#include "app/support/Colours.h"
#include "core/grid/GridCellText.h"
#include "core/grid/GridColumnSizer.h"
#include "core/text/NumberText.h"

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
		if (clicks == 2 && fGrid.onCellInvoked) {
			fGrid.onCellInvoked(row, column);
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
			fGrid.fLayout.SetColumnWidth(fDragColumn, where.x - left);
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
				if (selection.Active() && fGrid.onCellInvoked)
					fGrid.onCellInvoked(active.row, active.column);
				return;
			default:
				BView::KeyDown(bytes, count);
				return;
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
			CopyToClipboard(fGrid.fResult->Columns()[column].name);
		else if (chosen == fit)
			fGrid.FitColumn(column);
	}

	void DrawCell(int row, int column, BRect frame)
	{
		// Every second row is a little darker, and selected cells have the colour of a selected list item
		const bool isSelected = fGrid.fSelection.IsSelected(row, column);
		const rgb_color document = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		const rgb_color background = isSelected ? ui_color(B_LIST_SELECTED_BACKGROUND_COLOR)
			: row % 2 == 1 ? mix_color(document, ui_color(B_DOCUMENT_TEXT_COLOR), 8) : document;
		SetHighColor(background);
		SetLowColor(background);
		FillRect(frame);
		SetHighColor(Colours::GridLine());
		StrokeLine(frame.LeftBottom(), frame.RightBottom());
		StrokeLine(frame.RightTop(), frame.RightBottom());

		// The value: NULL and binary data dimmed, numbers at the right
		const ResultColumn& info = fGrid.fResult->Columns()[column];
		const CellValue value = fGrid.fResult->Cell(fGrid.DataRow(row), column);
		const rgb_color textColour = ui_color(isSelected ? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_DOCUMENT_TEXT_COLOR);
		SetHighColor(!value || info.kind == ValueKind::Binary ? mix_color(background, textColour, 135) : textColour);
		DrawText(GridCellText::DisplayText(value, info), frame, info.kind == ValueKind::Number && value);

		// The cell the keyboard moves from
		if (fGrid.fSelection.Active() == GridCell{ row, column } && IsFocus()) {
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
	}

	void DrawTitle(int column)
	{
		const BRect frame = HeaderFrame(column);
		const rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
		const rgb_color textColour = ui_color(B_PANEL_TEXT_COLOR);
		SetLowColor(panel);
		SetHighColor(tint_color(panel, B_DARKEN_1_TINT));
		StrokeLine(frame.RightTop(), frame.RightBottom());

		// The name in bold, then the type while there is room
		const ResultColumn& info = fGrid.fResult->Columns()[column];
		float right = frame.right - kCellPadding;
		if (column == fGrid.fSortedColumn)
			right -= kSortArrowSpace;
		const float baseline = frame.top + 5 + fAscent;
		SetFont(be_bold_font);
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
		if (column == fGrid.fSortedColumn) {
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
	fResult(std::move(result)),
	fCanvas(new GridCanvas(*this))
{
	fRowBar = new CallbackScrollBar("rows", B_VERTICAL, [this](float value) {
		fTopRow = static_cast<int>(std::lround(value));
		fCanvas->Invalidate();
	});
	fColumnBar = new CallbackScrollBar("columns", B_HORIZONTAL, [this](float value) {
		fLeft = std::round(value);
		fCanvas->Invalidate();
	});
	GridLayout()->AddView(fCanvas, 0, 0);
	GridLayout()->AddView(fRowBar, 1, 0);
	GridLayout()->AddView(fColumnBar, 0, 1);

	fLayout.SetRowHeight(fCanvas->RowHeight());
	fSelection.Reset(0, fResult->ColumnCount());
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
	const int rowCount = fResult->RowCount();
	if (rowCount == fLayout.RowCount())
		return;
	fLayout.SetRowCount(rowCount);
	fSelection.Resize(rowCount, fResult->ColumnCount());

	// Once, so columns do not move under the user's mouse
	if (!fHasColumnWidths) {
		fHasColumnWidths = true;
		SizeColumns();
	}
	UpdateScrollBars();
	fCanvas->Invalidate();
}


void
ResultGrid::SetComplete()
{
	fIsComplete = true;
	Update();
}


std::string
ResultGrid::DisplayText(int row, int column) const
{
	return GridCellText::DisplayText(fResult->Cell(DataRow(row), column), fResult->Columns()[column]);
}


void
ResultGrid::Copy(bool withHeaders, GridClipboard::Format format)
{
	if (!fSelection.HasSelection())
		return;
	const auto cellText = [this](int row, int column) {
		return GridCellText::ClipboardText(fResult->Cell(DataRow(row), column), fResult->Columns()[column]);
	};
	const auto columnName = [this](int column) { return fResult->Columns()[column].name; };
	CopyToClipboard(GridClipboard::BuildSelection(fSelection, cellText, columnName, withHeaders, format));
}


void
ResultGrid::ToggleSort(int column)
{
	// Rows that arrive later would end up in the wrong place
	if (!fIsComplete)
		return;

	if (column != fSortedColumn) {
		fSortedColumn = column;
		fIsDescending = false;
	} else if (!fIsDescending) {
		fIsDescending = true;
	} else {
		fSortedColumn = -1;
		fIsDescending = false;
	}

	if (fSortedColumn < 0) {
		fOrder.clear();
	} else {
		fOrder = GridCellText::SortedRows(fLayout.RowCount(),
			[this](int row) { return fResult->Cell(row, fSortedColumn); }, fResult->Columns()[fSortedColumn],
			fIsDescending);
	}
	fSelection.Reset(fLayout.RowCount(), fResult->ColumnCount());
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
	std::vector<double> widths;
	for (int column = 0; column < fResult->ColumnCount(); column++) {
		std::vector<CellValue> values;
		for (int row = 0; row < sampleCount; row++)
			values.push_back(fResult->Cell(row, column));
		widths.push_back(GridColumnSizer::Size(fResult->Columns()[column], values, measure));
	}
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
		values.push_back(fResult->Cell(DataRow(row), column));
	for (int row = fTopRow; row < std::min(fLayout.RowCount(), fTopRow + fCanvas->PageRows() + 1); row++)
		values.push_back(fResult->Cell(DataRow(row), column));
	fLayout.SetColumnWidth(column, GridColumnSizer::Size(fResult->Columns()[column], values, measure,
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

	const float left = static_cast<float>(fLayout.ColumnLeft(active.column));
	const float right = left + static_cast<float>(fLayout.ColumnWidth(active.column));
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
	UpdateScrollBars();
}

} // namespace spyhop
