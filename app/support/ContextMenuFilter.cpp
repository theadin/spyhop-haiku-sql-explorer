#include "app/support/ContextMenuFilter.h"

#include <View.h>

namespace spyhop {

ContextMenuFilter::ContextMenuFilter(Handler handler)
	:
	BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE, B_MOUSE_DOWN),
	fHandler(std::move(handler))
{
}


filter_result
ContextMenuFilter::Filter(BMessage* message, BHandler** target)
{
	int32 buttons = 0;
	BPoint where;
	BView* view = dynamic_cast<BView*>(*target);
	if (view == nullptr || message->FindInt32("buttons", &buttons) != B_OK || (buttons & B_SECONDARY_MOUSE_BUTTON) == 0
		|| message->FindPoint("be:view_where", &where) != B_OK) {
		return B_DISPATCH_MESSAGE;
	}

	fHandler(where, view->ConvertToScreen(where));
	return B_SKIP_MESSAGE;
}

} // namespace spyhop
