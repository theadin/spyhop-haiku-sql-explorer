#pragma once

#include <InterfaceDefs.h>
#include <MessageFilter.h>
#include <View.h>

#include <functional>

namespace spyhop {

// Shows or hides a view. Haiku counts the calls of Show and Hide, so calling one twice would need the other twice.
inline void
SetShown(BView* view, bool isShown)
{
	if (view->IsHidden(view) == isShown)
		isShown ? view->Show() : view->Hide();
}


// Sees the keys of a text box first. The function gets the key and says whether it used it up.
class KeyFilter : public BMessageFilter {
public:
	explicit KeyFilter(std::function<bool(char key, bool hasShift)> onKey)
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE, B_KEY_DOWN),
		fOnKey(std::move(onKey))
	{
	}

	filter_result Filter(BMessage* message, BHandler**) override
	{
		const char* bytes = nullptr;
		if (message->FindString("bytes", &bytes) != B_OK || bytes == nullptr)
			return B_DISPATCH_MESSAGE;
		return fOnKey(bytes[0], (modifiers() & B_SHIFT_KEY) != 0) ? B_SKIP_MESSAGE : B_DISPATCH_MESSAGE;
	}

private:
	const std::function<bool(char key, bool hasShift)> fOnKey;
};

} // namespace spyhop
