#include "app/support/ClipboardText.h"

#include <Clipboard.h>

namespace spyhop {

void
CopyToClipboard(const std::string& text)
{
	if (!be_clipboard->Lock())
		return;
	be_clipboard->Clear();
	be_clipboard->Data()->AddData("text/plain", B_MIME_TYPE, text.data(), text.size());
	be_clipboard->Commit();
	be_clipboard->Unlock();
}


std::string
TextFromClipboard()
{
	std::string text;
	if (!be_clipboard->Lock())
		return text;
	const void* data = nullptr;
	ssize_t size = 0;
	if (be_clipboard->Data()->FindData("text/plain", B_MIME_TYPE, &data, &size) == B_OK)
		text.assign(static_cast<const char*>(data), size);
	be_clipboard->Unlock();
	return text;
}

} // namespace spyhop
