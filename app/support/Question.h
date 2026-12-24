#pragma once

#include <functional>
#include <string>
#include <vector>

class BWindow;

// Messages and questions to the user
namespace spyhop::Question {

// Tells the user something and waits for OK
void Inform(const std::string& title, const std::string& text);
void Warn(const std::string& title, const std::string& text);

// Asks and gives the number of the pressed button, from the left. The last button is the default one, as everywhere in
// Haiku; the Escape key gives the first one. There can be up to three buttons.
int Ask(const std::string& title, const std::string& text, const std::vector<std::string>& buttons);

// True when the user pressed the button with the action, false for Cancel
bool Confirm(const std::string& title, const std::string& text, const std::string& action);

// The same with check boxes. What the user ticked is put into the choices when the answer is true.
struct Choice {
	std::string label;
	bool isChecked = false;
	std::string toolTip;
	// Can only be ticked together with the one before it
	bool needsPrevious = false;
};
bool ConfirmWithChoices(BWindow* owner, const std::string& title, const std::string& text, const std::string& action,
	std::vector<Choice>& choices);

// For the tests: answers every message and question instead of showing it. Null shows them again.
using Responder = std::function<int(const std::string& title, const std::string& text,
	const std::vector<std::string>& buttons)>;
void SetResponder(Responder responder);

} // namespace spyhop::Question
