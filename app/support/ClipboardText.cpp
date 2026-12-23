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

} // namespace spyhop
