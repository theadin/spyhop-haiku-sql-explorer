#include "app/snippets/SnippetWindow.h"

#include <Button.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <TextControl.h>

#include "app/editor/SqlEditor.h"
#include "app/support/Question.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageAccept = 'acpt';
constexpr uint32 kMessageCancel = 'cncl';
constexpr uint32 kMessageTag = 'stag';

} // namespace


std::optional<Snippet>
SnippetWindow::Edit(BWindow* owner, const std::string& title, const Snippet& snippet, const std::vector<std::string>& tags)
{
	const ModalPointer<SnippetWindow> window(new SnippetWindow(title, snippet, tags));
	return window->Go(owner) ? std::optional(window->fSnippet) : std::nullopt;
}


SnippetWindow::SnippetWindow(const std::string& title, const Snippet& snippet, const std::vector<std::string>& tags)
	:
	ModalWindow(title.c_str(), BSize(620, 420)),
	fSnippet(snippet),
	fName(new BTextControl("name", "Name:", snippet.name.c_str(), nullptr)),
	fTag(new BTextControl("tag", "Tag:", snippet.tag.c_str(), nullptr)),
	fContent(new SqlEditor("content"))
{
	fContent->SetSql(snippet.content);
	fContent->SetExplicitMinSize(BSize(300, 120));
	fTag->SetToolTip("One word or phrase to group snippets by. It can stay empty.");

	// The tags that are in use, to choose from
	BPopUpMenu* tagMenu = new BPopUpMenu("Choose", false, false);
	for (const std::string& tag : tags) {
		BMessage* message = new BMessage(kMessageTag);
		message->AddString("tag", tag.c_str());
		tagMenu->AddItem(new BMenuItem(tag.c_str(), message));
	}
	BMenuField* tagField = new BMenuField("tags", nullptr, tagMenu);
	tagField->SetEnabled(!tags.empty());

	BButton* accept = new BButton("ok", "Save", new BMessage(kMessageAccept));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(fName->CreateLabelLayoutItem(), 0, 0)
			.Add(fName->CreateTextViewLayoutItem(), 1, 0, 2)
			.Add(fTag->CreateLabelLayoutItem(), 0, 1)
			.Add(fTag->CreateTextViewLayoutItem(), 1, 1)
			.Add(tagField, 2, 1)
		.End()
		.Add(fContent, 1)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(new BButton("cancel", "Cancel", new BMessage(kMessageCancel)))
			.Add(accept)
		.End();
	tagMenu->SetTargetForItems(this);

	// Enter in the SQL is a line break, so it only presses the button in the boxes above it
	SetDefaultButton(accept);
	fName->MakeFocus();
	fName->TextView()->SelectAll();
}


void
SnippetWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageAccept:
			Accept();
			break;
		case kMessageCancel:
			Close(false);
			break;
		case kMessageTag: {
			const char* tag = nullptr;
			if (message->FindString("tag", &tag) == B_OK)
				fTag->SetText(tag);
			break;
		}
		default:
			ModalWindow::MessageReceived(message);
			break;
	}
}


void
SnippetWindow::Accept()
{
	// A name and some SQL are needed
	const std::string name(Ascii::Trim(fName->Text()));
	const std::string content = fContent->Text();
	if (name.empty()) {
		Question::Warn(Title(), "Please enter a name for the snippet.");
		fName->MakeFocus();
		return;
	}
	if (Ascii::Trim(content).empty()) {
		Question::Warn(Title(), "The snippet has no content.");
		fContent->MakeFocus();
		return;
	}
	fSnippet.name = name;
	fSnippet.tag = Ascii::Trim(fTag->Text());
	fSnippet.content = content;
	Close(true);
}

} // namespace spyhop
