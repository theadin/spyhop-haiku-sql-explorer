#include "app/grid/CellEditor.h"

#include <InterfaceDefs.h>

#include <optional>

namespace spyhop {

CellEditor::CellEditor()
	:
	BTextView(BRect(0, 0, 100, 20), "cell editor", BRect(0, 0, 100, 20), B_FOLLOW_NONE, B_WILL_DRAW | B_PULSE_NEEDED)
{
	SetWordWrap(false);
	SetDoesUndo(true);
	SetStylable(false);
}


void
CellEditor::Open(BRect frame, const std::string& text, bool selectsAll)
{
	MoveTo(frame.LeftTop());
	ResizeTo(frame.Width(), frame.Height());
	SetTextRect(Bounds().InsetByCopy(5, 2));
	AdoptSystemColors();
	SetText(text.data(), static_cast<int32>(text.size()));
	if (selectsAll)
		SelectAll();
	else
		Select(TextLength(), TextLength());
}


void
CellEditor::KeyDown(const char* bytes, int32 count)
{
	const bool hasShift = (modifiers() & B_SHIFT_KEY) != 0;
	const bool hasModifier = (modifiers() & (B_SHIFT_KEY | B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY)) != 0;
	int32 start, end;
	GetSelection(&start, &end);

	std::optional<Leave> leave;
	switch (bytes[0]) {
		case B_ESCAPE:
			leave = Leave::Cancel;
			break;
		case B_ENTER:
			leave = hasShift ? Leave::PreviousRow : Leave::NextRow;
			break;
		case B_TAB:
			leave = hasShift ? Leave::PreviousColumn : Leave::NextColumn;
			break;
		case B_UP_ARROW:
			if (!hasModifier)
				leave = Leave::Up;
			break;
		case B_DOWN_ARROW:
			if (!hasModifier)
				leave = Leave::Down;
			break;

		// While text is selected these keys end the selection first
		case B_LEFT_ARROW:
			if (!hasModifier && start == end && start == 0)
				leave = Leave::Left;
			break;
		case B_RIGHT_ARROW:
			if (!hasModifier && start == end && end == TextLength())
				leave = Leave::Right;
			break;
	}
	if (!leave || !onLeave(*leave))
		BTextView::KeyDown(bytes, count);
}


void
CellEditor::MakeFocus(bool isFocused)
{
	BTextView::MakeFocus(isFocused);
	if (!isFocused)
		onFocusLost();
}

} // namespace spyhop
