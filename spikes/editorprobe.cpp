// editorprobe - Phase 0 go/no-go test for the SQL editor (Scintilla with Lexilla's MySQL lexer) on Haiku.
//
// Opens a window with some SQL in it, checks that the lexer coloured it, and shows a completion list.
// It prints PASS or FAIL for each check and closes itself after a while, so it can be started over SSH and
// captured with Haiku's "screenshot" program in the meantime.
//
// Usage: editorprobe [seconds to stay open, default 20]
// The exit code is 0 only when nothing failed.

#include <Application.h>
#include <InterfaceDefs.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <Window.h>

// ILexer.h has to come before Lexilla.h, which uses its types
#include <ILexer.h>
#include <Lexilla.h>
#include <SciLexer.h>
#include <Scintilla.h>
#include <ScintillaView.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

// Sent to the window shortly after it opens, to run the checks
constexpr uint32 kMessageRunChecks = 'chck';

// The SQL shown in the editor. The checks below look for words in this text.
const char* const kSampleSql =
	"-- Spyhop editor test\n"
	"SELECT id, name, 'some text' AS note, 42 AS answer\n"
	"FROM `customers`\n"
	"WHERE id > 10;\n";

// Number of checks that failed, for the exit code
int gFailed = 0;


void
Report(bool passed, const char* check, const char* detail)
{
	if (!passed)
		gFailed++;
	std::printf("%s  %-20s %s\n", passed ? "PASS" : "FAIL", check, detail);
	std::fflush(stdout);
}


// Scintilla takes colours as 0xBBGGRR
sptr_t
SciColour(rgb_color colour)
{
	return colour.red | (colour.green << 8) | (colour.blue << 16);
}


// The editor: counts notifications, to prove they reach a subclass (the real app depends on that)
class ProbeEditor : public BScintillaView {
public:
	ProbeEditor()
		:
		BScintillaView("editor", 0, true, true, B_NO_BORDER),
		fNotificationCount(0)
	{
	}

	void NotificationReceived(SCNotification* notification) override
	{
		fNotificationCount++;
		BScintillaView::NotificationReceived(notification);
	}

	int NotificationCount() const { return fNotificationCount; }

private:
	int fNotificationCount;
};


class ProbeWindow : public BWindow {
public:
	ProbeWindow()
		:
		BWindow(BRect(100, 100, 800, 500), "Spyhop editor test", B_TITLED_WINDOW,
			B_QUIT_ON_WINDOW_CLOSE | B_AUTO_UPDATE_SIZE_LIMITS)
	{
		// Fill the window with the editor
		fEditor = new ProbeEditor();
		BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
			.Add(fEditor);

		SetUpColours();
		SetUpLexer();
		fEditor->SetText(kSampleSql);
	}

	void MessageReceived(BMessage* message) override
	{
		switch (message->what) {
			case kMessageRunChecks:
				RunChecks();
				break;

			default:
				BWindow::MessageReceived(message);
				break;
		}
	}

private:
	// System colours for the text and fixed colours for the SQL parts. The real app will choose the latter
	// by the brightness of the background.
	void SetUpColours()
	{
		fEditor->SendMessage(SCI_STYLESETFONT, STYLE_DEFAULT, reinterpret_cast<sptr_t>("Noto Sans Mono"));
		fEditor->SendMessage(SCI_STYLESETSIZE, STYLE_DEFAULT, 11);
		fEditor->SendMessage(SCI_STYLESETFORE, STYLE_DEFAULT, SciColour(ui_color(B_DOCUMENT_TEXT_COLOR)));
		fEditor->SendMessage(SCI_STYLESETBACK, STYLE_DEFAULT, SciColour(ui_color(B_DOCUMENT_BACKGROUND_COLOR)));

		// Copy the default style to all others before setting the individual colours
		fEditor->SendMessage(SCI_STYLECLEARALL);
		fEditor->SendMessage(SCI_STYLESETFORE, SCE_MYSQL_COMMENTLINE, SciColour(make_color(0, 128, 0)));
		fEditor->SendMessage(SCI_STYLESETFORE, SCE_MYSQL_MAJORKEYWORD, SciColour(make_color(0, 90, 220)));
		fEditor->SendMessage(SCI_STYLESETFORE, SCE_MYSQL_SQSTRING, SciColour(make_color(190, 60, 30)));
		fEditor->SendMessage(SCI_STYLESETFORE, SCE_MYSQL_NUMBER, SciColour(make_color(150, 0, 150)));

		// Line numbers in the first margin
		fEditor->SendMessage(SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
		fEditor->SendMessage(SCI_SETMARGINWIDTHN, 0, 32);
	}

	// Attaches Lexilla's MySQL lexer. Scintilla owns it from then on.
	void SetUpLexer()
	{
		Scintilla::ILexer5* lexer = CreateLexer("mysql");
		Report(lexer != nullptr, "create lexer", "Lexilla lexer \"mysql\"");
		if (lexer == nullptr)
			return;

		fEditor->SendMessage(SCI_SETILEXER, 0, reinterpret_cast<sptr_t>(lexer));

		// The lexer compares in lower case, so the keywords are given in lower case
		fEditor->SendMessage(SCI_SETKEYWORDS, 0, reinterpret_cast<sptr_t>("select from where as"));
	}

	// Style number the lexer gave to the first character of a word in the sample text
	int StyleAt(const char* word)
	{
		const char* found = std::strstr(kSampleSql, word);
		if (found == nullptr)
			return -1;
		return static_cast<int>(fEditor->SendMessage(SCI_GETSTYLEAT, found - kSampleSql));
	}

	void RunChecks()
	{
		// Style the whole text now instead of only the part that has been drawn
		fEditor->SendMessage(SCI_COLOURISE, 0, -1);

		Report(StyleAt("SELECT") == SCE_MYSQL_MAJORKEYWORD, "keyword style", "SELECT");
		Report(StyleAt("-- Spyhop") == SCE_MYSQL_COMMENTLINE, "comment style", "-- Spyhop editor test");
		Report(StyleAt("'some text'") == SCE_MYSQL_SQSTRING, "string style", "'some text'");
		Report(StyleAt("42") == SCE_MYSQL_NUMBER, "number style", "42");
		Report(fEditor->NotificationCount() > 0, "notifications", "received by the subclass");

		// Show a completion list at the end of the text, as the app's autocomplete will
		fEditor->MakeFocus();
		fEditor->SendMessage(SCI_DOCUMENTEND);
		fEditor->SendMessage(SCI_AUTOCSHOW, 0, reinterpret_cast<sptr_t>("customers invoices orders"));
		Report(fEditor->SendMessage(SCI_AUTOCACTIVE) != 0, "completion list", "customers, invoices, orders");
	}

	ProbeEditor* fEditor;
};

} // namespace


int
main(int argumentCount, char** arguments)
{
	// How long to stay open
	int secondsOpen = argumentCount > 1 ? std::atoi(arguments[1]) : 20;
	if (secondsOpen <= 0)
		secondsOpen = 20;

	BApplication application("application/x-vnd.Spyhop-EditorProbe");
	ProbeWindow* window = new ProbeWindow();
	window->Show();

	// Run the checks after one second, when the window has been drawn
	BMessage runChecks(kMessageRunChecks);
	BMessageRunner checksRunner(BMessenger(window), &runChecks, 1000000, 1);

	// Quit by itself after the given time
	BMessage quit(B_QUIT_REQUESTED);
	BMessageRunner quitRunner(be_app_messenger, &quit, static_cast<bigtime_t>(secondsOpen) * 1000000, 1);

	application.Run();

	std::printf("\n%d failed\n", gFailed);
	return gFailed == 0 ? 0 : 1;
}
