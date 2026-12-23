#include "app/viewer/ValueWindow.h"

#include <Button.h>
#include <LayoutBuilder.h>

#include "app/viewer/ValueView.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageSave = 'vsav';

constexpr float kWidth = 760;
constexpr float kHeight = 520;

} // namespace


void
ValueWindow::ShowText(BWindow* owner, const std::string& title, const std::string& text)
{
	(new ValueWindow(owner, title, new ValueView(text, false)))->Show();
}


void
ValueWindow::ShowBytes(BWindow* owner, const std::string& title, const std::string& bytes)
{
	(new ValueWindow(owner, title, new ValueView(bytes)))->Show();
}


ValueWindow::ValueWindow(BWindow* owner, const std::string& title, ValueView* view)
	:
	BWindow(BRect(0, 0, kWidth, kHeight), title.c_str(), B_DOCUMENT_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE | B_ASYNCHRONOUS_CONTROLS)
{
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(view, 1)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(B_USE_SMALL_SPACING)
			.AddGlue()
			.Add(new BButton("close", "Close", new BMessage(B_QUIT_REQUESTED)))
		.End();
	if (owner != nullptr)
		CenterIn(owner->Frame());
	MoveOnScreen();
	view->FocusText();
}


std::optional<std::string>
ValueEditWindow::Edit(BWindow* owner, const std::string& title, const std::string& text)
{
	const ModalPointer<ValueEditWindow> window(new ValueEditWindow(title, text));
	if (!window->Go(owner))
		return std::nullopt;

	// The window has a thread of its own, so its view is read with the window locked
	std::optional<std::string> edited;
	if (window->Lock()) {
		edited = window->fView->Text();
		window->Unlock();
	}
	return edited;
}


ValueEditWindow::ValueEditWindow(const std::string& title, const std::string& text)
	:
	ModalWindow(title.c_str(), BSize(kWidth, kHeight)),
	fView(new ValueView(text, true))
{
	BButton* save = new BButton("save", "Save", new BMessage(kMessageSave));
	save->SetToolTip("Puts the text into the grid. It is sent to the server when you apply the changes.");
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fView, 1)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(B_USE_SMALL_SPACING)
			.AddGlue()
			.Add(new BButton("cancel", "Cancel", new BMessage(B_QUIT_REQUESTED)))
			.Add(save)
		.End();
	fView->FocusText();
}


void
ValueEditWindow::MessageReceived(BMessage* message)
{
	if (message->what == kMessageSave)
		Close(true);
	else
		ModalWindow::MessageReceived(message);
}

} // namespace spyhop
