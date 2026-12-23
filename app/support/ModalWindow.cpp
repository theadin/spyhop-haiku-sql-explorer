#include "app/support/ModalWindow.h"

#include <OS.h>

namespace spyhop {

namespace {

// How often the calling window draws itself while the dialog is open, in microseconds
constexpr bigtime_t kUpdateInterval = 50000;

} // namespace


ModalWindow::ModalWindow(const char* title)
	:
	ModalWindow(title, BSize(300, 100), B_NOT_RESIZABLE)
{
}


ModalWindow::ModalWindow(const char* title, BSize initialSize)
	:
	ModalWindow(title, initialSize, 0)
{
}


ModalWindow::ModalWindow(const char* title, BSize initialSize, uint32 flags)
	:
	BWindow(BRect(BPoint(0, 0), initialSize), title, B_TITLED_WINDOW_LOOK, B_MODAL_APP_WINDOW_FEEL,
		B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE | B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE | flags),
	fDone(create_sem(0, "modal window"))
{
}


ModalWindow::~ModalWindow()
{
	delete_sem(fDone);
}


bool
ModalWindow::Go(BWindow* owner)
{
	// Take the size the content asks for before the position is chosen
	Layout(true);
	if (owner != nullptr)
		CenterIn(owner->Frame());
	else
		CenterOnScreen();
	MoveOnScreen();
	Show();

	// Wait for Close, and let the calling window draw what the dialog uncovers
	BWindow* caller = dynamic_cast<BWindow*>(BLooper::LooperForThread(find_thread(nullptr)));
	while (true) {
		const status_t status = acquire_sem_etc(fDone, 1, B_RELATIVE_TIMEOUT, kUpdateInterval);
		if (status == B_OK)
			return fIsAccepted;
		if (status != B_TIMED_OUT && status != B_INTERRUPTED)
			return false;
		if (caller != nullptr)
			caller->UpdateIfNeeded();
	}
}


bool
ModalWindow::QuitRequested()
{
	// The caller still has to read the answer, so the window only ends its Go
	Close(false);
	return false;
}


void
ModalWindow::Close(bool accepted)
{
	fIsAccepted = accepted;
	if (!IsHidden())
		Hide();
	release_sem(fDone);
}


void
ModalCloser::operator()(ModalWindow* window) const
{
	if (window->Lock())
		window->Quit();
}

} // namespace spyhop
