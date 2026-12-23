#pragma once

#include <Window.h>

#include <optional>
#include <string>

#include "app/support/ModalWindow.h"

namespace spyhop {

class ValueView;

// Shows a value that cannot be edited. The user closes the window when they like, so several values can be compared.
class ValueWindow : public BWindow {
public:
	static void ShowText(BWindow* owner, const std::string& title, const std::string& text);
	static void ShowBytes(BWindow* owner, const std::string& title, const std::string& bytes);

private:
	ValueWindow(BWindow* owner, const std::string& title, ValueView* view);
};


// Shows a value that can be edited. The changed text goes into the grid, not to the server.
class ValueEditWindow : public ModalWindow {
public:
	// The text when the user pressed Save, which can be the same as before
	static std::optional<std::string> Edit(BWindow* owner, const std::string& title, const std::string& text);

	void MessageReceived(BMessage* message) override;

private:
	ValueEditWindow(const std::string& title, const std::string& text);

	ValueView* fView;
};

} // namespace spyhop
