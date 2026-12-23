#include "app/grid/EditTable.h"

#include <ControlLook.h>
#include <Cursor.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <Window.h>

#include <algorithm>
#include <cmath>

#include "app/grid/CellEditor.h"
#include "app/support/Colours.h"

namespace spyhop {

namespace {

constexpr float kCellPadding = 6;

// The column with the row numbers, which is also the handle to drag a row
constexpr float kNumberWidth = 32;

// The arrow at the right of a cell with a menu
constexpr float kArrowWidth = 16;
constexpr float kResizeTolerance = 4;
constexpr float kMinColumnWidth = 24;

// The mouse has to move this far before a row is dragged
constexpr float kDragDistance = 5;


float
RowHeight()
{
	font_height height;
	be_plain_font->GetHeight(&height);
	return std::ceil(height.ascent) + std::ceil(height.descent) + 9;
}


// Draws text that is cut off when it is too long
void
DrawText(BView* view, const std::string& text, BRect frame, alignment align = B_ALIGN_LEFT)
{
	BFont font;
	view->GetFont(&font);
	font_height height;
	font.GetHeight(&height);
	BString shown(OneLine(text, 500).c_str());
	font.TruncateString(&shown, B_TRUNCATE_END, frame.Width() - 2 * kCellPadding);
	const float space = frame.Width() - 2 * kCellPadding - font.StringWidth(shown.String());
	const float left = frame.left + kCellPadding + (align == B_ALIGN_CENTER ? std::floor(space / 2) : 0);
	view->DrawString(shown.String(),
		BPoint(left, std::floor((frame.top + frame.bottom + height.ascent - height.descent) / 2)));
}

} // namespace


// #pragma mark - Titles


class EditTableHeader : public BView {
public:
	explicit EditTableHeader(EditTable& table)
		:
		BView("titles", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
		fTable(table)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		SetExplicitMinSize(BSize(20, RowHeight()));
		SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, RowHeight()));
	}

	void Draw(BRect) override
	{
		SetFont(be_plain_font);
		const BRect bounds = Bounds();
		for (int column = 0; column < static_cast<int>(fTable.fColumns.size()); column++) {
			SetHighUIColor(B_PANEL_TEXT_COLOR);
			const BRect frame = TitleFrame(column);
			DrawText(this, fTable.fColumns[column].title, frame,
				fTable.fColumns[column].kind == EditTable::Column::Kind::Check ? B_ALIGN_CENTER : B_ALIGN_LEFT);
			SetHighUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_2_TINT);
			StrokeLine(frame.RightTop(), frame.RightBottom());
		}
		SetHighUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_2_TINT);
		StrokeLine(bounds.LeftBottom(), bounds.RightBottom());
	}

	bool GetToolTipAt(BPoint where, BToolTip** toolTip) override
	{
		for (int column = 0; column < static_cast<int>(fTable.fColumns.size()); column++) {
			if (!TitleFrame(column).Contains(where) || fTable.fColumns[column].toolTip.empty())
				continue;
			SetToolTip(fTable.fColumns[column].toolTip.c_str());
			*toolTip = ToolTip();
			return true;
		}
		return false;
	}

	// The edges of the titles change the width of the columns
	void MouseDown(BPoint where) override
	{
		fResized = EdgeAt(where);
		if (fResized >= 0) {
			fTable.EndEdit();
			SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
		}
	}

	void MouseMoved(BPoint where, uint32, const BMessage*) override;
	void MouseUp(BPoint) override { fResized = -1; }

private:
	BRect TitleFrame(int column) const
	{
		const float left = fTable.ColumnLeft(column);
		return BRect(left, 0, left + fTable.fColumns[column].width - 1, Bounds().bottom);
	}

	int EdgeAt(BPoint where) const
	{
		for (int column = 0; column < static_cast<int>(fTable.fColumns.size()); column++) {
			if (std::abs(where.x - TitleFrame(column).right) <= kResizeTolerance)
				return column;
		}
		return -1;
	}

	EditTable& fTable;
	int fResized = -1;
};


// #pragma mark - Cells


class EditTableCanvas : public BView {
public:
	explicit EditTableCanvas(EditTable& table)
		:
		BView("cells", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE | B_FULL_UPDATE_ON_RESIZE),
		fTable(table),
		fRowHeight(RowHeight())
	{
		// Every pixel is drawn once, so nothing flickers
		SetViewColor(B_TRANSPARENT_COLOR);
		SetExplicitMinSize(BSize(60, 40));
		SetExplicitPreferredSize(BSize(400, 150));
	}

	BRect CellFrame(int row, int column) const
	{
		const float left = fTable.ColumnLeft(column);
		const float top = row * fRowHeight;
		return BRect(left, top, left + fTable.fColumns[column].width - 1, top + fRowHeight - 1);
	}

	float HeightOfRows() const { return fTable.fRowCount * fRowHeight; }

	// The titles move sideways with the cells
	void ScrollTo(BPoint where) override
	{
		BView::ScrollTo(where);
		fTable.fHeader->ScrollTo(where.x, 0);
	}

	void FrameResized(float, float) override { fTable.UpdateScrollBars(); }

	void MakeFocus(bool isFocused = true) override
	{
		BView::MakeFocus(isFocused);
		Invalidate();
	}

	void Draw(BRect updateRect) override
	{
		SetFont(be_plain_font);
		const int first = std::max(0, static_cast<int>(updateRect.top / fRowHeight));
		const int last = std::min(fTable.fRowCount - 1, static_cast<int>(updateRect.bottom / fRowHeight));
		for (int row = first; row <= last; row++) {
			DrawRowNumber(row);
			for (int column = 0; column < static_cast<int>(fTable.fColumns.size()); column++) {
				if (CellFrame(row, column).Intersects(updateRect))
					DrawCell(row, column);
			}
		}

		// Right of the cells and below them
		SetHighUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		const BRect bounds = Bounds();
		if (fTable.ContentWidth() <= bounds.right)
			FillRect(BRect(fTable.ContentWidth(), bounds.top, bounds.right, bounds.bottom));
		if (HeightOfRows() <= bounds.bottom)
			FillRect(BRect(bounds.left, HeightOfRows(), bounds.right, bounds.bottom));

		// Where a dragged row would go
		if (fGap >= 0) {
			SetHighUIColor(B_KEYBOARD_NAVIGATION_COLOR);
			const float top = std::max(0.0f, fGap * fRowHeight - 1);
			FillRect(BRect(bounds.left, top, bounds.right, top + 1));
		}
	}

	void MouseDown(BPoint where) override
	{
		// This also ends typing, because the text box loses the focus
		MakeFocus();
		int32 clicks = 1;
		if (BMessage* message = Window()->CurrentMessage())
			message->FindInt32("clicks", &clicks);
		const int row = static_cast<int>(where.y / fRowHeight);
		if (row >= fTable.fRowCount)
			return;
		fDraggedRow = fTable.onMove && fTable.fIsEditable ? row : -1;
		fDragStart = where;
		if (fDraggedRow >= 0)
			SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);

		int column = -1;
		for (int i = 0; i < static_cast<int>(fTable.fColumns.size()); i++) {
			if (CellFrame(row, i).Contains(where))
				column = i;
		}
		fTable.Select(row, column < 0 ? fTable.fColumn : column);
		if (column < 0)
			return;

		// A check box, a menu, or a second click on text
		using Kind = EditTable::Column::Kind;
		const Kind kind = fTable.fColumns[column].kind;
		const bool isOnArrow = fTable.fColumns[column].choices && where.x > CellFrame(row, column).right - kArrowWidth;
		if (kind == Kind::Check || kind == Kind::Choice || isOnArrow)
			fDraggedRow = -1;
		if (kind == Kind::Check)
			fTable.Toggle(row, column);
		else if (kind == Kind::Choice || isOnArrow)
			fTable.OpenMenu(row, column);
		else if (clicks == 2)
			fTable.BeginEdit(row, column);
	}

	void MouseMoved(BPoint where, uint32, const BMessage*) override
	{
		if (fDraggedRow < 0 || (fGap < 0 && std::abs(where.y - fDragStart.y) < kDragDistance))
			return;
		fGap = std::clamp(static_cast<int>(std::lround(where.y / fRowHeight)), 0, fTable.fRowCount);
		Invalidate();
	}

	void MouseUp(BPoint) override
	{
		const int row = fDraggedRow;
		const int gap = fGap;
		fDraggedRow = -1;
		fGap = -1;
		Invalidate();
		if (row >= 0 && gap >= 0)
			fTable.onMove(row, gap);
	}

	void KeyDown(const char* bytes, int32 count) override
	{
		const int row = fTable.fRow;
		const int column = fTable.fColumn;
		const bool hasRow = row >= 0;
		const int pageRows = std::max(1, static_cast<int>(Bounds().Height() / fRowHeight) - 1);
		const bool isCheck = fTable.fColumns[column].kind == EditTable::Column::Kind::Check;
		switch (bytes[0]) {
			case B_UP_ARROW:
				fTable.MoveSelection(-1, 0);
				break;
			case B_DOWN_ARROW:
				fTable.MoveSelection(1, 0);
				break;
			case B_LEFT_ARROW:
				fTable.MoveSelection(0, -1);
				break;
			case B_RIGHT_ARROW:
				fTable.MoveSelection(0, 1);
				break;
			case B_PAGE_UP:
				fTable.MoveSelection(-pageRows, 0);
				break;
			case B_PAGE_DOWN:
				fTable.MoveSelection(pageRows, 0);
				break;
			case B_ENTER:
				if (hasRow && isCheck)
					fTable.Toggle(row, column);
				else if (hasRow && !fTable.BeginEdit(row, column))
					fTable.OpenMenu(row, column);
				break;

			case B_FUNCTION_KEY: {
				int32 key = 0;
				const BMessage* message = Window()->CurrentMessage();
				if (hasRow && message != nullptr && message->FindInt32("key", &key) == B_OK && key == B_F2_KEY)
					fTable.BeginEdit(row, column);
				else
					BView::KeyDown(bytes, count);
				break;
			}

			default: {
				// The space bar works check boxes; other characters replace the text
				if (hasRow && isCheck && bytes[0] == B_SPACE) {
					fTable.Toggle(row, column);
					break;
				}
				const bool isCharacter = static_cast<unsigned char>(bytes[0]) >= B_SPACE && bytes[0] != B_DELETE;
				const bool hasCommand = (modifiers() & (B_COMMAND_KEY | B_CONTROL_KEY)) != 0;
				if (!hasRow || !isCharacter || hasCommand || !fTable.BeginEdit(row, column, std::string(bytes, count)))
					BView::KeyDown(bytes, count);
				break;
			}
		}
	}

private:
	void DrawRowNumber(int row)
	{
		const BRect frame(0, row * fRowHeight, kNumberWidth - 1, (row + 1) * fRowHeight - 1);
		SetHighUIColor(B_PANEL_BACKGROUND_COLOR, row == fTable.fRow ? B_DARKEN_2_TINT : B_NO_TINT);
		FillRect(frame);
		SetHighUIColor(B_PANEL_TEXT_COLOR);
		SetLowUIColor(B_PANEL_BACKGROUND_COLOR, row == fTable.fRow ? B_DARKEN_2_TINT : B_NO_TINT);
		DrawText(this, std::to_string(row + 1), frame, B_ALIGN_CENTER);
		SetHighColor(Colours::GridLine());
		StrokeLine(frame.LeftBottom(), frame.RightBottom());
	}

	void DrawCell(int row, int column)
	{
		const EditTable::Column& definition = fTable.fColumns[column];
		const BRect frame = CellFrame(row, column);
		const bool isRowSelected = row == fTable.fRow;

		// The background
		const rgb_color background = ui_color(isRowSelected ? B_LIST_SELECTED_BACKGROUND_COLOR : B_DOCUMENT_BACKGROUND_COLOR);
		const rgb_color textColor = ui_color(isRowSelected ? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_DOCUMENT_TEXT_COLOR);
		SetHighColor(background);
		SetLowColor(background);
		FillRect(frame);

		// The content
		if (definition.kind == EditTable::Column::Kind::Check) {
			const float size = std::min(frame.Height() - 6, 14.0f);
			BRect box(0, 0, size, size);
			box.OffsetTo(std::floor((frame.left + frame.right - size) / 2), std::floor((frame.top + frame.bottom - size) / 2));
			be_control_look->DrawCheckBox(this, box, box, ui_color(B_PANEL_BACKGROUND_COLOR),
				(fTable.isChecked(row, column) ? BControlLook::B_ACTIVATED : 0)
					| (fTable.fIsEditable ? 0 : BControlLook::B_DISABLED));
		} else {
			BRect textFrame = frame;
			if (definition.choices) {
				textFrame.right -= kArrowWidth;
				const BRect arrow(frame.right - kArrowWidth + 3, frame.top + 6, frame.right - 4, frame.bottom - 6);
				be_control_look->DrawArrowShape(this, const_cast<BRect&>(arrow), arrow, background, BControlLook::B_DOWN_ARROW, 0,
					B_DARKEN_4_TINT);
			}
			SetFont(fTable.isBold && fTable.isBold(row, column) ? be_bold_font : be_plain_font);
			SetHighColor(textColor);
			DrawText(this, fTable.textOf(row, column), textFrame);
			SetFont(be_plain_font);
		}

		// The lines, and the frame of the current cell
		SetHighColor(Colours::GridLine());
		StrokeLine(frame.RightTop(), frame.RightBottom());
		StrokeLine(frame.LeftBottom(), frame.RightBottom());
		if (isRowSelected && column == fTable.fColumn && IsFocus()) {
			SetHighUIColor(B_KEYBOARD_NAVIGATION_COLOR);
			StrokeRect(frame);
		}
	}

	EditTable& fTable;
	const float fRowHeight;

	// The row that may be dragged, and the gap it would go to; -1 for none
	int fDraggedRow = -1;
	int fGap = -1;
	BPoint fDragStart;
};


void
EditTableHeader::MouseMoved(BPoint where, uint32, const BMessage*)
{
	static const BCursor kResizeCursor(B_CURSOR_ID_RESIZE_EAST_WEST);
	SetViewCursor(fResized >= 0 || EdgeAt(where) >= 0 ? &kResizeCursor : B_CURSOR_SYSTEM_DEFAULT);
	if (fResized < 0)
		return;
	fTable.fColumns[fResized].width = std::max(kMinColumnWidth, where.x - fTable.ColumnLeft(fResized));
	fTable.UpdateScrollBars();
	fTable.fCanvas->Invalidate();
	Invalidate();
}


// #pragma mark - EditTable


EditTable::EditTable(const char* name, std::vector<Column> columns)
	:
	BGroupView(name, B_VERTICAL, 0),
	fColumns(std::move(columns)),
	fHeader(new EditTableHeader(*this)),
	fCanvas(new EditTableCanvas(*this)),
	fScrollView(new BScrollView("scroller", fCanvas, 0, true, true, B_NO_BORDER)),
	fEditor(new CellEditor())
{
	AddChild(fHeader);
	AddChild(fScrollView);
	fEditor->onLeave = [this](CellEditor::Leave leave) { return LeaveEditor(static_cast<int>(leave)); };
	fEditor->onFocusLost = [this] { EndEdit(); };
	fCanvas->AddChild(fEditor);
	fEditor->Hide();
}


void
EditTable::SetRowCount(int count)
{
	CancelEdit();
	fRowCount = count;
	fRow = std::min(fRow, count - 1);
	UpdateScrollBars();
	fCanvas->Invalidate();
}


void
EditTable::Select(int row, int column)
{
	const bool isOtherRow = row != fRow;
	fRow = std::clamp(row, -1, fRowCount - 1);
	fColumn = std::clamp(column, 0, static_cast<int>(fColumns.size()) - 1);
	ScrollToSelection();
	fCanvas->Invalidate();
	if (isOtherRow && onSelected)
		onSelected();
}


void
EditTable::Refresh()
{
	fCanvas->Invalidate();
}


void
EditTable::SetEditable(bool isEditable)
{
	CancelEdit();
	fIsEditable = isEditable;
	fCanvas->Invalidate();
}


void
EditTable::MoveSelection(int rows, int columns)
{
	if (fRowCount > 0)
		Select(std::clamp(fRow + rows, 0, fRowCount - 1), fColumn + columns);
}


void
EditTable::ScrollToSelection()
{
	if (fRow < 0 || Window() == nullptr)
		return;
	const BRect cell = fCanvas->CellFrame(fRow, fColumn);
	const BRect bounds = fCanvas->Bounds();
	BPoint target = bounds.LeftTop();
	if (cell.right > bounds.right)
		target.x += cell.right - bounds.right;
	target.x = std::min(target.x, fColumn == 0 ? 0 : cell.left);
	if (cell.bottom > bounds.bottom)
		target.y += cell.bottom - bounds.bottom;
	target.y = std::min(target.y, cell.top);

	// The scroll bars keep the target in their range and move the cells
	fScrollView->ScrollBar(B_HORIZONTAL)->SetValue(target.x);
	fScrollView->ScrollBar(B_VERTICAL)->SetValue(target.y);
}


void
EditTable::UpdateScrollBars()
{
	const auto update = [this](orientation direction, float content, float visible, float step) {
		BScrollBar* bar = fScrollView->ScrollBar(direction);
		bar->SetRange(0, std::max(0.0f, content - visible));
		bar->SetProportion(content > 0 ? std::min(1.0f, visible / content) : 1);
		bar->SetSteps(step, std::max(step, visible - step));
	};
	const BRect bounds = fCanvas->Bounds();
	update(B_HORIZONTAL, ContentWidth(), bounds.Width() + 1, 40);
	update(B_VERTICAL, fCanvas->HeightOfRows(), bounds.Height() + 1, RowHeight());
}


float
EditTable::ColumnLeft(int column) const
{
	float left = kNumberWidth;
	for (int i = 0; i < column; i++)
		left += fColumns[i].width;
	return left;
}


// #pragma mark - Changing cells


bool
EditTable::BeginEdit(int row, int column, const std::optional<std::string>& typed)
{
	if (!fIsEditable || fColumns[column].kind != Column::Kind::Text || row < 0 || row >= fRowCount || !EndEdit())
		return false;
	Select(row, column);
	BRect frame = fCanvas->CellFrame(row, column);
	frame.right -= fColumns[column].choices ? kArrowWidth : 1;
	frame.bottom -= 1;
	fEditor->Open(frame, typed.value_or(textOf(row, column)), !typed);
	fIsEditing = true;
	fEditor->Show();
	fEditor->MakeFocus();
	return true;
}


void
EditTable::CloseEditor()
{
	// Losing the focus must not end the edit a second time
	fIsEditing = false;
	if (fEditor->IsFocus())
		fCanvas->MakeFocus();
	fEditor->Hide();
}


bool
EditTable::EndEdit()
{
	if (!fIsEditing)
		return true;
	const std::string text = fEditor->Content();
	CloseEditor();
	const bool isAccepted = text == textOf(fRow, fColumn) || onText(fRow, fColumn, text);
	fCanvas->Invalidate();
	return isAccepted;
}


void
EditTable::CancelEdit()
{
	if (fIsEditing)
		CloseEditor();
}


bool
EditTable::LeaveEditor(int key)
{
	using Leave = CellEditor::Leave;
	const Leave leave = static_cast<Leave>(key);
	if (leave == Leave::Cancel) {
		CancelEdit();
		return true;
	}

	// These stay in the text
	if (leave == Leave::Left || leave == Leave::Right)
		return false;
	if (!EndEdit())
		return true;
	if (leave == Leave::Up || leave == Leave::PreviousRow)
		MoveSelection(-1, 0);
	else if (leave == Leave::Down || leave == Leave::NextRow)
		MoveSelection(1, 0);
	else {
		// Tab goes to the next cell with text in the row and opens it
		const int step = leave == Leave::NextColumn ? 1 : -1;
		for (int column = fColumn + step; column >= 0 && column < static_cast<int>(fColumns.size()); column += step) {
			if (fColumns[column].kind == Column::Kind::Text) {
				BeginEdit(fRow, column);
				break;
			}
		}
	}
	return true;
}


void
EditTable::Toggle(int row, int column)
{
	if (!fIsEditable || !EndEdit())
		return;
	onCheck(row, column, !isChecked(row, column));
	fCanvas->Invalidate();
}


void
EditTable::Choose(int row, int column, int choice)
{
	if (!fIsEditable || !EndEdit())
		return;
	onChoice(row, column, choice);
	fCanvas->Invalidate();
}


void
EditTable::OpenMenu(int row, int column)
{
	if (!fIsEditable || !fColumns[column].choices || !EndEdit())
		return;
	BPopUpMenu menu("choices", false, false);
	for (const Choice& choice : fColumns[column].choices(row)) {
		BMenuItem* item = new BMenuItem(choice.label.c_str(), nullptr);
		item->SetMarked(choice.isMarked);
		menu.AddItem(item);
	}
	if (menu.CountItems() == 0)
		return;
	if (BMenuItem* chosen = menu.Go(fCanvas->ConvertToScreen(fCanvas->CellFrame(row, column).LeftBottom())))
		Choose(row, column, menu.IndexOf(chosen));
}

} // namespace spyhop
