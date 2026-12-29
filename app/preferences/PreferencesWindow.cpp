#include "app/preferences/PreferencesWindow.h"

#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <TextControl.h>

#include "app/support/Question.h"
#include "core/preferences/PreferencesForm.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageAccept = 'acpt';
constexpr uint32 kMessageCancel = 'cncl';


// The explanation behind a field, paler than the labels
BStringView*
CreateHint(const char* text)
{
	BStringView* hint = new BStringView("hint", text);
	hint->SetHighUIColor(B_PANEL_TEXT_COLOR, B_LIGHTEN_1_TINT);
	return hint;
}

} // namespace


std::optional<AppSettings>
PreferencesWindow::Edit(BWindow* owner, const AppSettings& settings)
{
	const ModalPointer<PreferencesWindow> window(new PreferencesWindow(settings));
	return window->Go(owner) ? std::optional(window->fSettings) : std::nullopt;
}


PreferencesWindow::PreferencesWindow(const AppSettings& settings)
	:
	ModalWindow("Preferences"),
	fSettings(settings)
{
	// The fields, with the values that are in use
	const PreferencesForm form = PreferencesForm::From(settings);
	fRowLimit = new BTextControl("row limit", "Row limit per result:", form.rowLimit.c_str(), nullptr);
	fFontSize = new BTextControl("font size", "Editor font size:", form.editorFontSize.c_str(), nullptr);
	fRefresh = new BTextControl("refresh", "Refresh every (s):", form.refreshSeconds.c_str(), nullptr);
	fManualCommit = new BCheckBox("manual commit",
		"Start new SQL tabs in manual-commit mode (changes wait for Commit or Rollback)", nullptr);
	fManualCommit->SetValue(form.startTabsInManualCommit ? B_CONTROL_ON : B_CONTROL_OFF);

	// One line for each number: label, field, hint
	BButton* accept = new BButton("ok", "OK", new BMessage(kMessageAccept));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(fRowLimit->CreateLabelLayoutItem(), 0, 0)
			.Add(fRowLimit->CreateTextViewLayoutItem(), 1, 0)
			.Add(CreateHint("0 = no limit"), 2, 0)
			.Add(fFontSize->CreateLabelLayoutItem(), 0, 1)
			.Add(fFontSize->CreateTextViewLayoutItem(), 1, 1)
			.Add(CreateHint("applies to new SQL tabs"), 2, 1)
			.Add(fRefresh->CreateLabelLayoutItem(), 0, 2)
			.Add(fRefresh->CreateTextViewLayoutItem(), 1, 2)
			.Add(CreateHint("status and connections pages"), 2, 2)
		.End()
		.Add(fManualCommit)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton("cancel", "Cancel", new BMessage(kMessageCancel)))
			.Add(accept)
		.End();

	// The user can type straight away
	SetDefaultButton(accept);
	fRowLimit->MakeFocus();
	fRowLimit->TextView()->SelectAll();
}


void
PreferencesWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageAccept:
			Accept();
			break;
		case kMessageCancel:
			Close(false);
			break;
		default:
			ModalWindow::MessageReceived(message);
			break;
	}
}


void
PreferencesWindow::Accept()
{
	const PreferencesForm form = { fRowLimit->Text(), fFontSize->Text(), fRefresh->Text(),
		fManualCommit->Value() == B_CONTROL_ON };
	const std::optional<PreferencesForm::Problem> problem = form.ApplyTo(fSettings);
	if (!problem) {
		Close(true);
		return;
	}

	// Say what is wrong, and go to that field
	Question::Warn(Title(), problem->text);
	BTextControl* field = problem->field == PreferencesForm::Field::RowLimit ? fRowLimit
		: problem->field == PreferencesForm::Field::EditorFontSize ? fFontSize : fRefresh;
	field->MakeFocus();
	field->TextView()->SelectAll();
}

} // namespace spyhop
