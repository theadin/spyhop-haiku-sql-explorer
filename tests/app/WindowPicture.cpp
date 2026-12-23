#include "tests/app/WindowPicture.h"

#include <Bitmap.h>
#include <BitmapStream.h>
#include <File.h>
#include <Layout.h>
#include <Region.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <View.h>
#include <Window.h>

namespace {

// Views in a bitmap are not asked to draw themselves, so it is done here, from the back to the front
void
DrawTree(BView* view)
{
	if (view->IsHidden(view))
		return;

	// What the server does before it asks a view to draw
	view->PushState();
	if (view->ViewColor() != B_TRANSPARENT_COLOR) {
		view->SetHighColor(view->ViewColor());
		view->FillRect(view->Bounds());
	}
	view->PopState();
	if ((view->Flags() & B_WILL_DRAW) != 0) {
		view->PushState();
		view->Draw(view->Bounds());
		view->PopState();
	}
	for (BView* child = view->ChildAt(0); child != nullptr; child = child->NextSibling())
		DrawTree(child);
	if ((view->Flags() & B_DRAW_ON_CHILDREN) != 0)
		view->DrawAfterChildren(view->Bounds());
}

} // namespace


bool
SaveViewPicture(BView* view, const std::string& path)
{
	BWindow* window = view->Window();
	BLayout* layout = window->GetLayout();
	const BRect frame = view->Frame();
	BBitmap* bitmap = new BBitmap(frame.OffsetToCopy(B_ORIGIN), B_BITMAP_ACCEPTS_VIEWS, B_RGB32);
	if (bitmap->InitCheck() != B_OK) {
		delete bitmap;
		return false;
	}

	// Draw it in the bitmap's own window
	view->RemoveSelf();
	if (bitmap->Lock()) {
		bitmap->AddChild(view);
		view->MoveTo(B_ORIGIN);
		view->ResizeTo(frame.Width(), frame.Height());
		view->Layout(true);
		DrawTree(view);
		view->Sync();
		view->RemoveSelf();
		bitmap->Unlock();
	}
	if (layout != nullptr)
		layout->AddView(view);
	else
		window->AddChild(view);

	// Write the file. The stream owns the bitmap from here on.
	BBitmapStream stream(bitmap);
	BFile file(path.c_str(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	return BTranslatorRoster::Default()->Translate(&stream, nullptr, nullptr, &file, B_PNG_FORMAT) == B_OK;
}
