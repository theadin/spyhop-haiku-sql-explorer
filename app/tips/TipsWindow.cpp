#include "app/tips/TipsWindow.h"

#include <Button.h>
#include <LayoutBuilder.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextView.h>

#include "app/support/ClipboardText.h"
#include "app/support/Colours.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageCopy = 'tcpy';

// Longer statements are shortened in the line at the top
constexpr size_t kMaxStatementLength = 300;


// The word in front of a tip, and its colour
std::pair<const char*, rgb_color>
Describe(QueryTip::Severity severity)
{
	switch (severity) {
		case QueryTip::Severity::Warning:
			return { "WARNING", Colours::Error() };
		case QueryTip::Severity::Suggestion:
			return { "SUGGESTION", Colours::IsDark() ? make_color(120, 180, 255) : make_color(0, 90, 190) };
		default:
			return { "INFO", Colours::Dimmed() };
	}
}


void
Append(BTextView* view, const std::string& text, const BFont& font, rgb_color colour)
{
	text_run_array runs;
	runs.count = 1;
	runs.runs[0] = { 0, font, colour };
	view->Insert(view->TextLength(), text.c_str(), static_cast<int32>(text.size()), &runs);
}


// All tips as one text, so any part of it can be selected and copied
BTextView*
CreateTipsText(const std::vector<QueryTip>& tips)
{
	BTextView* view = new BTextView("tips");
	view->SetStylable(true);
	view->MakeEditable(false);
	view->SetInsets(10, 8, 10, 8);

	const BFont plain(be_plain_font);
	const BFont bold(be_bold_font);
	const rgb_color textColour = ui_color(B_DOCUMENT_TEXT_COLOR);
	for (size_t i = 0; i < tips.size(); i++) {
		const QueryTip& tip = tips[i];
		const auto [word, colour] = Describe(tip.severity);
		Append(view, i > 0 ? "\n\n" : "", plain, textColour);
		Append(view, std::string(word) + "  ", bold, colour);
		Append(view, tip.title + "\n", bold, textColour);
		Append(view, tip.detail, plain, textColour);
		if (tip.suggestedSql)
			Append(view, "\n" + *tip.suggestedSql, BFont(be_fixed_font), textColour);
	}
	if (tips.empty()) {
		Append(view, "No problems found.\n", bold, textColour);
		Append(view, "The statement looks fine as far as these checks can tell.", plain, textColour);
	}
	return view;
}

} // namespace


TipsWindow::TipsWindow(BWindow* owner, const std::string& statement, const std::vector<QueryTip>& tips)
	:
	BWindow(BRect(0, 0, 720, 480), "Query Tips", B_DOCUMENT_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE | B_ASYNCHRONOUS_CONTROLS)
{
	for (const QueryTip& tip : tips)
		fSuggestedSql += tip.suggestedSql ? (fSuggestedSql.empty() ? "" : "\n") + *tip.suggestedSql : "";

	// The statement on one line
	BStringView* statementView = new BStringView("statement", OneLine(statement, kMaxStatementLength).c_str());
	statementView->SetFont(be_fixed_font);
	statementView->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
	statementView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	statementView->SetTruncation(B_TRUNCATE_END);

	BScrollView* scrollView
		= new BScrollView("tips scroll", CreateTipsText(tips), B_WILL_DRAW | B_FRAME_EVENTS, false, true);
	scrollView->SetExplicitMinSize(BSize(300, 150));

	BTextView* note = new BTextView("note");
	note->SetText("Tips are suggestions based on the SQL text, the tables' indexes and the server's execution plan. Check them "
		"before adding an index: every index makes inserts and updates a little slower.");
	note->MakeEditable(false);
	note->MakeSelectable(false);
	note->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	const rgb_color noteColour = ui_color(B_PANEL_TEXT_COLOR);
	note->SetFontAndColor(be_plain_font, B_FONT_ALL, &noteColour);

	BButton* copyButton = new BButton("copy", "Copy suggested SQL", new BMessage(kMessageCopy));
	copyButton->SetEnabled(!fSuggestedSql.empty());
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(statementView, 0)
		.Add(scrollView, 1)
		.Add(note, 0)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(copyButton)
			.Add(new BButton("close", "Close", new BMessage(B_QUIT_REQUESTED)))
		.End();
	if (owner != nullptr)
		CenterIn(owner->Frame());
	MoveOnScreen();
}


void
TipsWindow::MessageReceived(BMessage* message)
{
	if (message->what == kMessageCopy)
		CopyToClipboard(fSuggestedSql);
	else
		BWindow::MessageReceived(message);
}

} // namespace spyhop
