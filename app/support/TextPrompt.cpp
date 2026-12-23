#include "app/support/TextPrompt.h"

#include <Button.h>
#include <LayoutBuilder.h>
#include <TextControl.h>

#include "core/text/Ascii.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageAccept = 'acpt';
constexpr uint32 kMessageCancel = 'cncl';

TextPrompt::Responder gResponder;

} // namespace


std::optional<std::string>
TextPrompt::Ask(BWindow* owner, const std::string& title, const std::string& label, const std::string& text,
	const std::string& action)
{
	if (gResponder)
		return gResponder(title);
	const ModalPointer<TextPrompt> window(new TextPrompt(title, label, text, action));
	if (!window->Go(owner))
		return std::nullopt;
	return std::string(Ascii::Trim(window->fText->Text()));
}


void
TextPrompt::SetResponder(Responder responder)
{
	gResponder = std::move(responder);
}


TextPrompt::TextPrompt(const std::string& title, const std::string& label, const std::string& text,
	const std::string& action)
	:
	ModalWindow(title.c_str()),
	fText(new BTextControl("text", label.c_str(), text.c_str(), nullptr))
{
	fText->SetExplicitMinSize(BSize(360, B_SIZE_UNSET));
	BButton* accept = new BButton("accept", action.c_str(), new BMessage(kMessageAccept));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(fText)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton("cancel", "Cancel", new BMessage(kMessageCancel)))
			.Add(accept)
		.End();
	SetDefaultButton(accept);
	fText->MakeFocus();
}


void
TextPrompt::MessageReceived(BMessage* message)
{
	if (message->what == kMessageAccept)
		Close(true);
	else if (message->what == kMessageCancel)
		Close(false);
	else
		ModalWindow::MessageReceived(message);
}

} // namespace spyhop
