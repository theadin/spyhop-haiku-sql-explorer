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

constexpr uint32 kMessageButton = 'butn';
constexpr uint32 kMessageCopyAll = 'cpya';

ReviewWindow::Responder gResponder;


SqlEditor*
CreateSqlView(const std::string& sql, bool isReadOnly = true)
{
	SqlEditor* view = new SqlEditor("sql", isReadOnly);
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
	return Choose(owner, title, explanation, shownSql, { "Cancel", action }) == 1;
}


std::optional<std::string>
ReviewWindow::Edit(BWindow* owner, const std::string& title, const std::string& explanation, const std::string& sql,
	const std::string& action)
{
	std::string script = sql;
	return Present(owner, title, explanation, script, { "Cancel", action }, true) == 1 ? std::optional(script) : std::nullopt;
}


int
ReviewWindow::Choose(BWindow* owner, const std::string& title, const std::string& explanation,
	const std::string& shownSql, const std::vector<std::string>& buttons)
{
	std::string script = shownSql;
	return Present(owner, title, explanation, script, buttons, false);
}


int
ReviewWindow::Present(BWindow* owner, const std::string& title, const std::string& explanation, std::string& sql,
	const std::vector<std::string>& buttons, bool isEditable)
{
	if (gResponder)
		return gResponder(title, sql);
	const ModalPointer<ReviewWindow> window(new ReviewWindow(title, explanation, sql, buttons, isEditable));
	if (!window->Go(owner))
		return 0;

	// The window has a thread of its own, so its view is read with the window locked
	if (isEditable && window->Lock()) {
		sql = dynamic_cast<SqlEditor*>(window->FindView("sql"))->Text();
		window->Unlock();
	}
	return window->fAnswer;
}


void
ReviewWindow::SetResponder(Responder responder)
{
	gResponder = std::move(responder);
}


ReviewWindow::ReviewWindow(const std::string& title, const std::string& explanation, const std::string& shownSql,
	const std::vector<std::string>& buttons, bool isEditable)
	:
	ModalWindow(title.c_str(), BSize(740, 460))
{
	// What will happen
	BTextView* text = new BTextView("explanation");
	text->SetText(explanation.c_str());
	text->MakeEditable(false);
	text->MakeSelectable(false);
	text->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	const rgb_color textColour = ui_color(B_PANEL_TEXT_COLOR);
	text->SetFontAndColor(be_plain_font, B_FONT_ALL, &textColour);

	BGroupView* buttonRow = new BGroupView(B_HORIZONTAL);
	for (size_t i = 0; i < buttons.size(); i++) {
		BMessage* message = new BMessage(kMessageButton);
		message->AddInt32("answer", static_cast<int32>(i));
		buttonRow->AddChild(new BButton(buttons[i].c_str(), buttons[i].c_str(), message));
	}
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(text, 0)
		.Add(CreateSqlView(shownSql, !isEditable), 1)
		.AddGroup(B_HORIZONTAL)
			.Add(new BButton("copy", "Copy SQL", new BMessage(kMessageCopyAll)))
			.AddGlue()
			.Add(buttonRow)
		.End();

	// The first button changes nothing. It has the focus, so pressing Enter without looking does no harm.
	buttonRow->ChildAt(0)->MakeFocus();
}


void
ReviewWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageButton: {
			int32 answer = 0;
			message->FindInt32("answer", &answer);
			fAnswer = answer;
			Close(answer > 0);
			break;
		}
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
