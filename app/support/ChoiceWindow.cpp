#include "app/support/ChoiceWindow.h"

#include <Button.h>
#include <CheckBox.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <StringView.h>

namespace spyhop {

namespace {

constexpr uint32 kMessageAccept = 'acpt';
constexpr uint32 kMessageCancel = 'cncl';
constexpr uint32 kMessageTicked = 'tick';

} // namespace


ChoiceWindow::ChoiceWindow(const std::string& title, const std::string& text, const std::string& action,
	const std::vector<Question::Choice>& choices)
	:
	ModalWindow(title.c_str())
{
	BGroupView* boxes = new BGroupView(B_VERTICAL, 0);
	for (const Question::Choice& choice : choices) {
		BCheckBox* box = new BCheckBox(choice.label.c_str(), choice.label.c_str(), new BMessage(kMessageTicked));
		box->SetValue(choice.isChecked ? B_CONTROL_ON : B_CONTROL_OFF);
		box->SetToolTip(choice.toolTip.c_str());
		boxes->AddChild(box);
		fBoxes.push_back(box);
		fNeedsPrevious.push_back(choice.needsPrevious);
	}
	BButton* accept = new BButton("accept", action.c_str(), new BMessage(kMessageAccept));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(new BStringView("text", text.c_str()))
		.Add(boxes)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton("cancel", "Cancel", new BMessage(kMessageCancel)))
			.Add(accept)
		.End();
	SetDefaultButton(accept);
	UpdateBoxes();
}


void
ChoiceWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageAccept:
			Close(true);
			break;
		case kMessageCancel:
			Close(false);
			break;
		case kMessageTicked:
			UpdateBoxes();
			break;
		default:
			ModalWindow::MessageReceived(message);
			break;
	}
}


void
ChoiceWindow::UpdateBoxes()
{
	for (size_t i = 1; i < fBoxes.size(); i++) {
		if (fNeedsPrevious[i])
			fBoxes[i]->SetEnabled(fBoxes[i - 1]->IsEnabled() && fBoxes[i - 1]->Value() == B_CONTROL_ON);
	}
}


std::vector<bool>
ChoiceWindow::Checked() const
{
	std::vector<bool> checked;
	for (const BCheckBox* box : fBoxes)
		checked.push_back(box->IsEnabled() && box->Value() == B_CONTROL_ON);
	return checked;
}

} // namespace spyhop
