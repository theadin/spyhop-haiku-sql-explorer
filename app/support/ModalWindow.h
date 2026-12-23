#pragma once

#include <Window.h>

#include <memory>

namespace spyhop {

// A dialog that the user has to answer before the app goes on. Go() waits for the answer, like BAlert::Go: the calling
// window keeps drawing itself but handles nothing else, so nothing can change behind the dialog.
class ModalWindow : public BWindow {
public:
	// Shows the dialog in front of a window (null: in the middle of the screen). True when the user accepted it. The
	// window still exists afterwards, so the answer can be read from it; ModalPointer deletes it.
	bool Go(BWindow* owner);

	bool QuitRequested() override;

protected:
	// A dialog is as small as its content allows, unless it can be resized and starts with a size
	explicit ModalWindow(const char* title);
	ModalWindow(const char* title, BSize initialSize);
	~ModalWindow() override;

	// Ends the dialog
	void Close(bool accepted);

private:
	ModalWindow(const char* title, BSize initialSize, uint32 flags);

	sem_id fDone;
	bool fIsAccepted = false;
};


// Holds a dialog and closes it the way a window has to be closed
struct ModalCloser {
	void operator()(ModalWindow* window) const;
};
template<typename Dialog>
using ModalPointer = std::unique_ptr<Dialog, ModalCloser>;

} // namespace spyhop
