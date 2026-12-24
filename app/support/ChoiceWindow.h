#pragma once

#include <string>
#include <vector>

#include "app/support/ModalWindow.h"
#include "app/support/Question.h"

class BCheckBox;

namespace spyhop {

// A question with check boxes, which an alert cannot have. Question::ConfirmWithChoices shows it.
class ChoiceWindow : public ModalWindow {
public:
	ChoiceWindow(const std::string& title, const std::string& text, const std::string& action,
		const std::vector<Question::Choice>& choices);

	std::vector<bool> Checked() const;

	void MessageReceived(BMessage* message) override;

private:
	// A box that needs the one above it can only be used when that one is ticked
	void UpdateBoxes();

	std::vector<BCheckBox*> fBoxes;
	std::vector<bool> fNeedsPrevious;
};

} // namespace spyhop
