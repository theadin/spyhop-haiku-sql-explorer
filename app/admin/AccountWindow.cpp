#include "app/admin/AccountWindow.h"

#include <Button.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>

#include "app/support/Question.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageAccept = 'acpt';
constexpr uint32 kMessageCancel = 'cncl';


BTextControl*
AddField(BGridLayout* grid, const char* name, const char* label, bool isPassword)
{
	BTextControl* field = new BTextControl(name, label, "", nullptr);
	if (isPassword)
		field->TextView()->HideTyping(true);
	const int32 row = grid->CountRows();
	grid->AddItem(field->CreateLabelLayoutItem(), 0, row);
	BLayoutItem* text = field->CreateTextViewLayoutItem();
	text->SetExplicitMinSize(BSize(280, B_SIZE_UNSET));
	grid->AddItem(text, 1, row);
	return field;
}

} // namespace


AccountWindow::AccountWindow(const std::optional<std::string>& accountName)
	:
	ModalWindow(accountName ? "Set Password" : "New Account")
{
	BGridView* fields = new BGridView(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING);
	BGridLayout* grid = fields->GridLayout();
	BGroupView* top = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	if (accountName)
		top->AddChild(new BStringView("account", ("New password for " + *accountName + ":").c_str()));
	else {
		fUserName = AddField(grid, "user name", "User name:", false);
		fHost = AddField(grid, "host", "Connects from:", false);
		fHost->SetText("%");
		fHost->SetToolTip("A host name or an address. % stands for any text, so % alone means every host.");
	}
	fPassword = AddField(grid, "password", "Password:", true);
	fRepeated = AddField(grid, "repeated", "Repeat it:", true);
	top->AddChild(fields);

	BButton* accept = new BButton("accept", "Continue", new BMessage(kMessageAccept));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(top)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton("cancel", "Cancel", new BMessage(kMessageCancel)))
			.Add(accept)
		.End();
	SetDefaultButton(accept);
	(fUserName != nullptr ? fUserName : fPassword)->MakeFocus();
}


std::optional<AccountWindow::Answer>
AccountWindow::AskForAccount(BWindow* owner)
{
	const ModalPointer<AccountWindow> window(new AccountWindow(std::nullopt));
	if (!window->Go(owner))
		return std::nullopt;
	return Answer{ std::string(Ascii::Trim(window->fUserName->Text())), std::string(Ascii::Trim(window->fHost->Text())),
		window->fPassword->Text() };
}


std::optional<std::string>
AccountWindow::AskForPassword(BWindow* owner, const std::string& accountName)
{
	const ModalPointer<AccountWindow> window(new AccountWindow(accountName));
	if (!window->Go(owner))
		return std::nullopt;
	return std::string(window->fPassword->Text());
}


void
AccountWindow::MessageReceived(BMessage* message)
{
	if (message->what == kMessageAccept)
		Accept();
	else if (message->what == kMessageCancel)
		Close(false);
	else
		ModalWindow::MessageReceived(message);
}


void
AccountWindow::Accept()
{
	// An empty name would be the account for everybody, and an empty host is one that nobody can use
	if (fUserName != nullptr && (Ascii::Trim(fUserName->Text()).empty() || Ascii::Trim(fHost->Text()).empty())) {
		Question::Inform(Title(), "Enter a user name and where the user connects from.");
		return;
	}
	if (std::string(fPassword->Text()) != fRepeated->Text()) {
		Question::Inform(Title(), "The two passwords are not the same. Type them again.");
		fPassword->MakeFocus();
		return;
	}
	if (fUserName == nullptr && fPassword->Text()[0] == '\0') {
		Question::Inform(Title(), "Enter the new password.");
		return;
	}
	Close(true);
}

} // namespace spyhop
