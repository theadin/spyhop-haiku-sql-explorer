#include "app/support/FindBar.h"

#include <Button.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <TextControl.h>

#include "app/support/Colours.h"
#include "app/support/ViewTools.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageText = 'ftxt';
constexpr uint32 kMessageOption = 'fopt';
constexpr uint32 kMessagePrevious = 'fprv';
constexpr uint32 kMessageNext = 'fnxt';
constexpr uint32 kMessageClose = 'fcls';


// A small button that stays pressed
BButton*
CreateOption(const char* name, const char* label, const char* toolTip)
{
	BButton* button = new BButton(name, label, new BMessage(kMessageOption));
	button->SetBehavior(BButton::B_TOGGLE_BEHAVIOR);
	button->SetToolTip(toolTip);
	button->SetExplicitMinSize(BSize(button->StringWidth(label) + 18, B_SIZE_UNSET));
	return button;
}

} // namespace


FindBar::FindBar()
	:
	BGroupView("find bar", B_HORIZONTAL, B_USE_SMALL_SPACING),
	fTextBox(new BTextControl("find text", "Find:", "", nullptr)),
	fCaseButton(CreateOption("find case", "Aa", "Match case")),
	fWordButton(CreateOption("find word", "ab", "Whole words only")),
	fRegexButton(CreateOption("find regex", ".*", "Regular expression")),
	fPreviousButton(new BButton("find previous", "Previous", new BMessage(kMessagePrevious))),
	fNextButton(new BButton("find next", "Next", new BMessage(kMessageNext))),
	fCloseButton(new BButton("find close", "Close", new BMessage(kMessageClose))),
	fStatus(new BStringView("find status", ""))
{
	fTextBox->SetModificationMessage(new BMessage(kMessageText));
	fTextBox->SetExplicitMinSize(BSize(150, B_SIZE_UNSET));
	fTextBox->SetExplicitMaxSize(BSize(360, B_SIZE_UNSET));
	fPreviousButton->SetToolTip("Shift+Enter");
	fNextButton->SetToolTip("Enter");
	fStatus->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
	fStatus->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fStatus->SetTruncation(B_TRUNCATE_END);
	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_SPACING, 3, B_USE_SMALL_SPACING, 3)
		.Add(fTextBox, 3)
		.AddGroup(B_HORIZONTAL, 0)
			.Add(fCaseButton)
			.Add(fWordButton)
			.Add(fRegexButton)
		.End()
		.Add(fPreviousButton)
		.Add(fNextButton)
		.Add(fStatus, 2)
		.Add(fCloseButton);
}


void
FindBar::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fTextBox->SetTarget(this);
	for (BButton* button : { fCaseButton, fWordButton, fRegexButton, fPreviousButton, fNextButton, fCloseButton })
		button->SetTarget(this);

	// Enter finds the next one, Shift+Enter the one before, and Escape closes the bar
	fTextBox->TextView()->AddFilter(new KeyFilter([this](char key, bool hasShift) {
		if (key == B_ENTER)
			onStep(!hasShift);
		else if (key == B_ESCAPE)
			onClose();
		return key == B_ENTER || key == B_ESCAPE;
	}));
}


void
FindBar::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageText:
			// Also sent after the app changed the text
			if (fText != fTextBox->Text()) {
				fText = fTextBox->Text();
				onTextChanged(fText);
			}
			break;
		case kMessageOption:
			onOptionsChanged({ fCaseButton->Value() != 0, fWordButton->Value() != 0, fRegexButton->Value() != 0 });
			break;
		case kMessagePrevious:
			onStep(false);
			break;
		case kMessageNext:
			onStep(true);
			break;
		case kMessageClose:
			onClose();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
FindBar::Set(const std::string& text, const TextSearch::Options& options)
{
	fText = text;
	fTextBox->SetText(text.c_str());
	fCaseButton->SetValue(options.matchCase);
	fWordButton->SetValue(options.wholeWord);
	fRegexButton->SetValue(options.isRegex);
}


void
FindBar::SetStatus(const std::string& text, bool isError)
{
	fStatusText = text;
	fStatus->SetHighColor(isError ? Colours::Error() : ui_color(B_PANEL_TEXT_COLOR));
	fStatus->SetText(text.c_str());
	fStatus->Invalidate();
}


void
FindBar::FocusText()
{
	fTextBox->MakeFocus();
	fTextBox->TextView()->SelectAll();
}

} // namespace spyhop
