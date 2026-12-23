#pragma once

#include <functional>
#include <optional>
#include <string>

#include "app/support/ModalWindow.h"

class BTextControl;

namespace spyhop {

// Asks for one line of text
class TextPrompt : public ModalWindow {
public:
	// Empty when the user cancelled
	static std::optional<std::string> Ask(BWindow* owner, const std::string& title, const std::string& label,
		const std::string& text, const std::string& action);

	// For the tests: answers instead of showing the window. Null shows it again.
	using Responder = std::function<std::optional<std::string>(const std::string& title)>;
	static void SetResponder(Responder responder);

	void MessageReceived(BMessage* message) override;

private:
	TextPrompt(const std::string& title, const std::string& label, const std::string& text, const std::string& action);

	BTextControl* fText;
};

} // namespace spyhop
