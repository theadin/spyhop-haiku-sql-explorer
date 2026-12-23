#pragma once

#include <TextView.h>

#include <functional>
#include <string>

namespace spyhop {

// The text box that lies over a cell of the results grid while the user types into it. It only knows its text; the grid
// decides what the keys do that leave the cell.
class CellEditor : public BTextView {
public:
	enum class Leave {
		Cancel,			// Escape
		NextRow,		// Enter
		PreviousRow,
		NextColumn,		// Tab
		PreviousColumn,
		Up,				// The arrow keys: up and down always, left and right at the end of the text
		Down,
		Left,
		Right
	};

	CellEditor();

	// True when the key was used up
	std::function<bool(Leave)> onLeave;
	std::function<void()> onFocusLost;

	// Shows the text over a cell. With all of it selected, typing replaces it.
	void Open(BRect frame, const std::string& text, bool selectsAll);

	std::string Content() const { return std::string(Text(), TextLength()); }

	void KeyDown(const char* bytes, int32 count) override;
	void MakeFocus(bool isFocused = true) override;
};

} // namespace spyhop
