#pragma once

#include <MessageFilter.h>
#include <Point.h>

#include <functional>

namespace spyhop {

// Calls a function when the right mouse button is pressed in a view, for lists that have no context menu of their own.
// Add it to the view with AddFilter, which makes the view its owner. The function runs before the menu is shown, so it can
// select the row under the mouse.
class ContextMenuFilter : public BMessageFilter {
public:
	// where is in the view, screenWhere on the screen
	using Handler = std::function<void(BPoint where, BPoint screenWhere)>;

	explicit ContextMenuFilter(Handler handler);

	filter_result Filter(BMessage* message, BHandler** target) override;

private:
	Handler fHandler;
};

} // namespace spyhop
