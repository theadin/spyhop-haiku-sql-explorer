#include "app/workspace/SqlTextWindow.h"

#include <Button.h>
#include <LayoutBuilder.h>
#include <ScrollView.h>
#include <SeparatorView.h>
#include <TextView.h>

#include "app/editor/SqlEditor.h"
#include "app/support/ClipboardText.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageAccept = 'acpt';
constexpr uint32 kMessageCancel = 'cncl';
constexpr uint32 kMessageCopyAll = 'cpya';

ReviewWindow::Responder gResponder;


SqlEditor*
CreateSqlView(const std::string& sql)
{
	SqlEditor* view = new SqlEditor("sql", true);
	view->SetSql(sql);
	view->SetExplicitMinSize(BSize(300, 120));
	view->SetExplicitPreferredSize(BSize(700, 320));
	return view;
}

} // namespace


bool
ReviewWindow::Confirm(BWindow* owner, const std::string& title, const std::string& explanation,
	const std::string& shownSql, const std::string& action)
{
	if (gResponder)
		return gResponder(title, shownSql);
	const ModalPointer<ReviewWindow> window(new ReviewWindow(title, explanation, shownSql, action));
	return window->Go(owner);
}


void
ReviewWindow::SetResponder(Responder responder)
{
	gResponder = std::move(responder);
}


ReviewWindow::ReviewWindow(const std::string& title, const std::string& explanation, const std::string& shownSql,
	const std::string& action)
	:
	ModalWindow(title.c_str(), true)
{
	// What will happen
	BTextView* text = new BTextView("explanation");
	text->SetText(explanation.c_str());
	text->MakeEditable(false);
	text->MakeSelectable(false);
	text->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	const rgb_color textColour = ui_color(B_PANEL_TEXT_COLOR);
	text->SetFontAndColor(be_plain_font, B_FONT_ALL, &textColour);

	// Cancel has the focus, so pressing Enter without looking changes nothing
	BButton* cancel = new BButton("cancel", "Cancel", new BMessage(kMessageCancel));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(text, 0)
		.Add(CreateSqlView(shownSql), 1)
		.AddGroup(B_HORIZONTAL)
			.Add(new BButton("copy", "Copy SQL", new BMessage(kMessageCopyAll)))
			.AddGlue()
			.Add(cancel)
			.Add(new BButton("accept", action.c_str(), new BMessage(kMessageAccept)))
		.End();
	cancel->MakeFocus();
}


void
ReviewWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageAccept:
			Close(true);
			break;
		case kMessageCancel:
			Close(false);
			break;
		case kMessageCopyAll:
			CopyToClipboard(dynamic_cast<SqlEditor*>(FindView("sql"))->Text());
			break;
		default:
			ModalWindow::MessageReceived(message);
			break;
	}
}


SqlTextWindow::SqlTextWindow(BWindow* owner, const std::string& title, const std::string& sql)
	:
	BWindow(BRect(0, 0, 760, 500), title.c_str(), B_DOCUMENT_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE | B_ASYNCHRONOUS_CONTROLS),
	fSql(sql)
{
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(CreateSqlView(sql), 1)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(B_USE_SMALL_SPACING)
			.AddGlue()
			.Add(new BButton("copy", "Copy SQL", new BMessage(kMessageCopyAll)))
			.Add(new BButton("close", "Close", new BMessage(B_QUIT_REQUESTED)))
		.End();
	if (owner != nullptr)
		CenterIn(owner->Frame());
	MoveOnScreen();
}


void
SqlTextWindow::MessageReceived(BMessage* message)
{
	if (message->what == kMessageCopyAll)
		CopyToClipboard(fSql);
	else
		BWindow::MessageReceived(message);
}

} // namespace spyhop
