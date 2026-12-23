#include "app/editor/SqlEditor.h"

#include <MessageFilter.h>
#include <Window.h>

// ILexer.h has to come before Lexilla.h, which uses its types
#include <ILexer.h>
#include <Lexilla.h>
#include <SciLexer.h>
#include <Scintilla.h>

#include <algorithm>

#include "app/support/Colours.h"
#include "core/sql/SqlCompletionContext.h"
#include "core/sql/SqlKeywords.h"
#include "core/sql/SqlLineCommenter.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// Number of the indicator that marks the running statement. The first eight belong to the lexers.
constexpr int kRunningIndicator = 8;

// The list shows at most this many entries; more letters narrow it down
constexpr size_t kMaxShownItems = 300;

// Between the entries of the list. Names can hold any other character.
constexpr char kItemSeparator = '\n';


// Scintilla takes colours as 0xBBGGRR
sptr_t
SciColour(rgb_color colour)
{
	return colour.red | (colour.green << 8) | (colour.blue << 16);
}


// A word list for the lexer, which compares in lower case
std::string
WordList(const std::vector<std::string>& words)
{
	std::string list;
	for (const std::string& word : words)
		list += Ascii::ToLower(word) + ' ';
	return list;
}


// What the list shows for an entry: "orders (table)"
std::string
ItemText(const CompletionItem& item)
{
	std::string text = item.Name();
	if (item.ShowsKind())
		text += "  (" + item.kind + ")";
	std::replace(text.begin(), text.end(), kItemSeparator, ' ');
	return text;
}

} // namespace


// Sees the keys and drops of the text view before Scintilla does
class SqlEditor::InputFilter : public BMessageFilter {
public:
	explicit InputFilter(SqlEditor& editor)
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE),
		fEditor(editor)
	{
	}

	filter_result Filter(BMessage* message, BHandler**) override
	{
		// Control+Space opens the suggestions. Command+Space is a shortcut of the menu.
		int32 key = 0;
		if (message->what == B_KEY_DOWN && message->FindInt32("raw_char", &key) == B_OK && key == B_SPACE
			&& (modifiers() & (B_CONTROL_KEY | B_COMMAND_KEY)) == B_CONTROL_KEY) {
			fEditor.ShowCompletions();
			return B_SKIP_MESSAGE;
		}
		if (!message->WasDropped())
			return B_DISPATCH_MESSAGE;

		// Files from Tracker are opened
		std::vector<entry_ref> files;
		entry_ref file;
		for (int32 i = 0; message->FindRef("refs", i, &file) == B_OK; i++)
			files.push_back(file);
		if (!files.empty()) {
			if (fEditor.onFilesDropped)
				fEditor.onFilesDropped(files);
			return B_SKIP_MESSAGE;
		}

		// Text goes where it is dropped, for example a name from the navigator. A drag that started in the editor itself is
		// left to Scintilla, which then moves the text.
		const char* text = nullptr;
		ssize_t size = 0;
		if (!message->HasString(kNavigatorDragMark)
			|| message->FindData("text/plain", B_MIME_TYPE, reinterpret_cast<const void**>(&text), &size) != B_OK) {
			return B_DISPATCH_MESSAGE;
		}
		fEditor.DropAt(message->DropPoint(), std::string(text, size));
		return B_SKIP_MESSAGE;
	}

	static constexpr const char* kNavigatorDragMark = "spyhop:name";

private:
	SqlEditor& fEditor;
};


SqlEditor::SqlEditor(const char* name, bool isReadOnly)
	:
	BScintillaView(name, 0, true, true, B_NO_BORDER)
{
	Target()->AddFilter(new InputFilter(*this));

	// The language. Scintilla becomes the owner of the lexer.
	SendMessage(SCI_SETCODEPAGE, SC_CP_UTF8);
	SendMessage(SCI_SETEOLMODE, SC_EOL_LF);
	SendMessage(SCI_SETILEXER, 0, reinterpret_cast<sptr_t>(CreateLexer("mysql")));
	SendMessage(SCI_SETKEYWORDS, 0, reinterpret_cast<sptr_t>(WordList(SqlKeywords::Keywords()).c_str()));
	SendMessage(SCI_SETKEYWORDS, 2, reinterpret_cast<sptr_t>(WordList(SqlKeywords::DataTypes()).c_str()));
	SendMessage(SCI_SETKEYWORDS, 3, reinterpret_cast<sptr_t>(WordList(SqlKeywords::Functions()).c_str()));

	// Tabs become four blanks
	SendMessage(SCI_SETTABWIDTH, 4);
	SendMessage(SCI_SETUSETABS, 0);

	// Line numbers in the first margin, and no other margins
	SendMessage(SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
	SendMessage(SCI_SETMARGINWIDTHN, 1, 0);
	SendMessage(SCI_SETSCROLLWIDTH, 100);
	SendMessage(SCI_SETSCROLLWIDTHTRACKING, 1);

	// The list of suggestions. It is filled in our own order, and the entry is inserted by us and not by Scintilla.
	SendMessage(SCI_AUTOCSETSEPARATOR, kItemSeparator);
	SendMessage(SCI_AUTOCSETTYPESEPARATOR, 1);
	SendMessage(SCI_AUTOCSETIGNORECASE, 1);
	SendMessage(SCI_AUTOCSETORDER, SC_ORDER_CUSTOM);
	SendMessage(SCI_AUTOCSETAUTOHIDE, 0);
	SendMessage(SCI_AUTOCSETMAXHEIGHT, 12);
	SendMessage(SCI_AUTOCSETMAXWIDTH, 70);

	SetColours();
	if (isReadOnly)
		SendMessage(SCI_SETREADONLY, 1);
}


SqlEditor::~SqlEditor()
{
}


void
SqlEditor::MessageReceived(BMessage* message)
{
	// The user chose other colours in the Appearance preferences
	if (message->what == B_COLORS_UPDATED)
		SetColours();
	BScintillaView::MessageReceived(message);
}


void
SqlEditor::SetColours()
{
	// The system's document colours, copied to all styles
	const rgb_color background = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	const rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	font_family family;
	be_fixed_font->GetFamilyAndStyle(&family, nullptr);
	SendMessage(SCI_STYLESETFONT, STYLE_DEFAULT, reinterpret_cast<sptr_t>(family));
	SendMessage(SCI_STYLESETSIZEFRACTIONAL, STYLE_DEFAULT, static_cast<sptr_t>(fFontSize * SC_FONT_SIZE_MULTIPLIER));
	SendMessage(SCI_STYLESETFORE, STYLE_DEFAULT, SciColour(text));
	SendMessage(SCI_STYLESETBACK, STYLE_DEFAULT, SciColour(background));
	SendMessage(SCI_STYLECLEARALL);

	// The parts of the language, brighter on a dark background
	const bool isDark = Colours::IsDark();
	const auto setColour = [this](std::initializer_list<int> styles, rgb_color colour) {
		for (const int style : styles)
			SendMessage(SCI_STYLESETFORE, style, SciColour(colour));
	};
	setColour({ SCE_MYSQL_MAJORKEYWORD, SCE_MYSQL_KEYWORD },
		isDark ? make_color(110, 170, 255) : make_color(0, 80, 200));
	setColour({ SCE_MYSQL_DATABASEOBJECT }, isDark ? make_color(80, 200, 190) : make_color(0, 120, 120));
	setColour({ SCE_MYSQL_FUNCTION }, isDark ? make_color(220, 190, 110) : make_color(130, 80, 0));
	setColour({ SCE_MYSQL_STRING, SCE_MYSQL_SQSTRING, SCE_MYSQL_DQSTRING },
		isDark ? make_color(230, 150, 120) : make_color(170, 40, 20));
	setColour({ SCE_MYSQL_NUMBER }, isDark ? make_color(200, 150, 240) : make_color(130, 0, 150));
	setColour({ SCE_MYSQL_COMMENT, SCE_MYSQL_COMMENTLINE }, isDark ? make_color(120, 190, 110) : make_color(0, 115, 0));

	// The margin with the line numbers
	SendMessage(SCI_STYLESETFORE, STYLE_LINENUMBER, SciColour(Colours::Dimmed()));
	SendMessage(SCI_STYLESETBACK, STYLE_LINENUMBER, SciColour(mix_color(background, text, 12)));
	SendMessage(SCI_SETMARGINWIDTHN, 0,
		SendMessage(SCI_TEXTWIDTH, STYLE_LINENUMBER, reinterpret_cast<sptr_t>("_9999")));

	// Caret, selection and the line the caret is in
	SendMessage(SCI_SETCARETFORE, SciColour(text));
	SendMessage(SCI_SETSELBACK, 1, SciColour(mix_color(background, ui_color(B_CONTROL_HIGHLIGHT_COLOR), 110)));
	SendMessage(SCI_SETCARETLINEVISIBLE, 1);
	SendMessage(SCI_SETCARETLINEBACK, SciColour(mix_color(background, text, 10)));

	// The statement that is running
	SendMessage(SCI_INDICSETSTYLE, kRunningIndicator, INDIC_FULLBOX);
	SendMessage(SCI_INDICSETUNDER, kRunningIndicator, 1);
	SendMessage(SCI_INDICSETFORE, kRunningIndicator, SciColour(ui_color(B_CONTROL_HIGHLIGHT_COLOR)));
	SendMessage(SCI_INDICSETALPHA, kRunningIndicator, 60);
	SendMessage(SCI_INDICSETOUTLINEALPHA, kRunningIndicator, 120);
}


// #pragma mark - Text


std::string
SqlEditor::Text()
{
	const size_t length = SendMessage(SCI_GETLENGTH);
	std::string text(length + 1, '\0');
	SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<sptr_t>(text.data()));
	text.resize(length);
	return text;
}


size_t
SqlEditor::Caret()
{
	return SendMessage(SCI_GETCURRENTPOS);
}


size_t
SqlEditor::SelectionStart()
{
	return SendMessage(SCI_GETSELECTIONSTART);
}


size_t
SqlEditor::SelectionEnd()
{
	return SendMessage(SCI_GETSELECTIONEND);
}


void
SqlEditor::AllAttached()
{
	BScintillaView::AllAttached();

	// Scintilla can only make its fonts when its inner view is in a window. When it needed them earlier, for example to
	// place the caret, it takes them for made and crashes later. Setting the styles again and asking for the height of a
	// line makes the fonts now.
	SetColours();
	SendMessage(SCI_TEXTHEIGHT, 0);
}


void
SqlEditor::SetSql(const std::string& text)
{
	// A read-only editor also refuses text from the app
	fIsSettingText = true;
	const bool isReadOnly = SendMessage(SCI_GETREADONLY) != 0;
	SendMessage(SCI_SETREADONLY, 0);
	SendMessage(SCI_CLEARALL);
	SendMessage(SCI_ADDTEXT, text.size(), reinterpret_cast<sptr_t>(text.data()));
	SendMessage(SCI_CONVERTEOLS, SC_EOL_LF);
	SendMessage(SCI_EMPTYUNDOBUFFER);
	SendMessage(SCI_GOTOPOS, 0);
	SendMessage(SCI_SETREADONLY, isReadOnly);
	fIsSettingText = false;
}


void
SqlEditor::InsertAtCaret(const std::string& text)
{
	SendMessage(SCI_REPLACESEL, 0, reinterpret_cast<sptr_t>(text.c_str()));
	SendMessage(SCI_SCROLLCARET);
}


void
SqlEditor::AppendStatement(const std::string& sql)
{
	// End the text that is there: with a delimiter when the last statement has none, and a line break
	const std::string text = Text();
	const std::string_view trimmed = Ascii::Trim(text);
	std::string addition;
	if (!trimmed.empty()) {
		if (!trimmed.ends_with(';'))
			addition += ';';
		addition += text.ends_with('\n') && addition.empty() ? "\n" : "\n\n";
	}
	const size_t start = text.size() + addition.size();
	addition += sql;
	if (!Ascii::Trim(sql).ends_with(';'))
		addition += ';';

	SendMessage(SCI_BEGINUNDOACTION);
	SendMessage(SCI_APPENDTEXT, addition.size(), reinterpret_cast<sptr_t>(addition.data()));
	SendMessage(SCI_ENDUNDOACTION);
	Select(start, text.size() + addition.size());
}


void
SqlEditor::Select(size_t start, size_t end)
{
	SendMessage(SCI_SETSEL, start, end);
	SendMessage(SCI_SCROLLCARET);
}


void
SqlEditor::DropAt(BPoint where, const std::string& text)
{
	const BPoint point = Target()->ConvertFromScreen(where);
	const sptr_t position = SendMessage(SCI_POSITIONFROMPOINT, static_cast<uptr_t>(point.x), static_cast<sptr_t>(point.y));
	SendMessage(SCI_SETEMPTYSELECTION, position);
	InsertAtCaret(text);
	MakeFocus();
}


// #pragma mark - Commands


void
SqlEditor::ToggleComment()
{
	// From the last line to the first, so the earlier offsets stay right
	const SqlCommentToggle toggle = SqlLineCommenter::GetToggle(Text(), SelectionStart(), SelectionEnd());
	SendMessage(SCI_BEGINUNDOACTION);
	for (auto offset = toggle.offsets.rbegin(); offset != toggle.offsets.rend(); ++offset) {
		if (toggle.uncomment)
			SendMessage(SCI_DELETERANGE, *offset, 1);
		else
			SendMessage(SCI_INSERTTEXT, *offset, reinterpret_cast<sptr_t>("#"));
	}
	SendMessage(SCI_ENDUNDOACTION);
}


void
SqlEditor::DuplicateLine()
{
	SendMessage(SCI_SELECTIONDUPLICATE);
}


void
SqlEditor::SetFontSize(double size)
{
	fFontSize = size;
	SetColours();
}


void
SqlEditor::Highlight(size_t start, size_t length)
{
	ClearHighlight();
	SendMessage(SCI_SETINDICATORCURRENT, kRunningIndicator);
	SendMessage(SCI_INDICATORFILLRANGE, start, length);
}


void
SqlEditor::ClearHighlight()
{
	SendMessage(SCI_SETINDICATORCURRENT, kRunningIndicator);
	SendMessage(SCI_INDICATORCLEARRANGE, 0, SendMessage(SCI_GETLENGTH));
}


// #pragma mark - Autocomplete


void
SqlEditor::SetCompletionSource(std::unique_ptr<SqlCompletionSource> source)
{
	fCompletion = std::move(source);
}


void
SqlEditor::NotificationReceived(SCNotification* notification)
{
	switch (notification->nmhdr.code) {
		case SCN_MODIFIED:
			if ((notification->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) != 0 && !fIsSettingText
				&& onModified) {
				onModified();
			}
			break;

		case SCN_CHARADDED:
			CharacterAdded(notification->ch);
			break;

		case SCN_AUTOCCHARDELETED:
			// Fewer letters match more names
			if (!ShowGeneral(fWasOpenedOnDemand))
				SendMessage(SCI_AUTOCCANCEL);
			break;

		case SCN_AUTOCSELECTION:
			// Enter, Tab or a double click
			AcceptCompletion(SendMessage(SCI_AUTOCGETCURRENT));
			break;
	}
	BScintillaView::NotificationReceived(notification);
}


void
SqlEditor::CharacterAdded(int character)
{
	// A new line starts as far to the right as the one above
	if (character == '\n') {
		const sptr_t line = SendMessage(SCI_LINEFROMPOSITION, Caret());
		if (line > 0) {
			SendMessage(SCI_SETLINEINDENTATION, line, SendMessage(SCI_GETLINEINDENTATION, line - 1));
			SendMessage(SCI_GOTOPOS, SendMessage(SCI_GETLINEINDENTPOSITION, line));
		}
		return;
	}
	if (fCompletion == nullptr)
		return;

	// Only the first blank behind a word opens a list, so more blanks do not bring it back
	const size_t caret = Caret();
	if (character == ' ') {
		SendMessage(SCI_AUTOCCANCEL);
		if (caret >= 2 && !Ascii::IsSpace(static_cast<char>(SendMessage(SCI_GETCHARAT, caret - 2))) && !ShowJoin())
			ShowNamesAfterKeyword();
		return;
	}

	// A letter opens the list or narrows it down; any other character closes it. Nothing is inserted without Enter or Tab.
	const bool isWordCharacter = character > 127 || Ascii::IsWordCharacter(static_cast<char>(character));
	const bool wasOnDemand = IsCompletionShown() && fWasOpenedOnDemand;
	if ((character != '.' && !isWordCharacter) || !ShowGeneral(wasOnDemand && character != '.'))
		SendMessage(SCI_AUTOCCANCEL);
}


void
SqlEditor::ShowCompletions()
{
	if (fCompletion != nullptr && !ShowJoin())
		ShowGeneral(true);
}


bool
SqlEditor::IsCompletionShown()
{
	return SendMessage(SCI_AUTOCACTIVE) != 0;
}


bool
SqlEditor::ShowGeneral(bool isOnDemand)
{
	const std::string text = Text();
	const size_t caret = Caret();
	if (fCompletion == nullptr || SqlCompletionContext::IsInsideComment(text, caret))
		return false;
	std::optional<CompletionResult> result = fCompletion->GetCompletions(text, caret);
	if (!result)
		return false;

	// By itself the list waits for two letters, except behind a dot
	const std::string typed = text.substr(result->startOffset, caret - result->startOffset);
	if (!isOnDemand && result->kind != CompletionResult::Kind::Qualified
		&& (typed.size() < 2 || Ascii::IsDigit(typed[0]))) {
		return false;
	}

	// Names that start with what was typed come before names that only contain it
	if (!typed.empty()) {
		std::erase_if(result->items,
			[&](const CompletionItem& item) { return !Ascii::ContainsIgnoreCase(item.text, typed); });
		std::stable_partition(result->items.begin(), result->items.end(),
			[&](const CompletionItem& item) { return Ascii::StartsWithIgnoreCase(item.text, typed); });

		// Nothing is left to complete when the word is already there
		if (!isOnDemand && result->items.size() == 1 && Ascii::EqualsIgnoreCase(result->items[0].text, typed))
			return false;
	}
	if (result->items.empty())
		return false;
	OpenList(*result);
	fWasOpenedOnDemand = isOnDemand;
	return true;
}


bool
SqlEditor::ShowJoin()
{
	// The condition behind "JOIN table", or the tables behind "JOIN"
	const std::string text = Text();
	const size_t caret = Caret();
	if (SqlCompletionContext::IsInsideComment(text, caret))
		return false;
	std::optional<CompletionResult> result = fCompletion->GetJoinConditions(text, caret);
	if (!result || result->items.empty())
		result = fCompletion->GetJoinTables(text, caret);
	if (!result || result->items.empty())
		return false;
	OpenList(*result);
	return true;
}


void
SqlEditor::ShowNamesAfterKeyword()
{
	// Behind WHERE, AND, OR and ON a column is expected, and behind FROM a table
	const std::string text = Text();
	const size_t caret = Caret();
	if (SqlCompletionContext::IsInsideComment(text, caret))
		return;
	const std::string_view before = std::string_view(text).substr(0, caret);
	const bool expectsColumn = SqlCompletionContext::IsRightAfterConditionKeyword(before);
	if (!expectsColumn && !SqlCompletionContext::IsRightAfterFrom(before))
		return;

	// While the names are still being read there would only be keywords, which are in the way here
	const std::optional<CompletionResult> result = fCompletion->GetCompletions(text, caret);
	if (result && std::any_of(result->items.begin(), result->items.end(), [&](const CompletionItem& item) {
			return expectsColumn ? item.IsColumn() : item.IsTable();
		})) {
		OpenList(*result);
	}
}


void
SqlEditor::OpenList(const CompletionResult& result)
{
	fShownItems = result.items;
	if (fShownItems.size() > kMaxShownItems)
		fShownItems.resize(kMaxShownItems);
	fCompletionStart = result.startOffset;
	fCompletionKind = result.kind;
	fWasOpenedOnDemand = false;

	std::string list;
	for (const CompletionItem& item : fShownItems) {
		if (!list.empty())
			list += kItemSeparator;
		list += ItemText(item);
	}
	SendMessage(SCI_AUTOCSHOW, Caret() - fCompletionStart, reinterpret_cast<sptr_t>(list.c_str()));
}


void
SqlEditor::AcceptCompletion(size_t index)
{
	SendMessage(SCI_AUTOCCANCEL);
	if (index >= fShownItems.size())
		return;

	// The word that is there is replaced, also the part of it behind the caret
	const std::string text = Text();
	size_t end = Caret();
	while (fCompletionKind != CompletionResult::Kind::JoinCondition && end < text.size()
		&& Ascii::IsWordCharacter(text[end])) {
		end++;
	}
	const CompletionItem item = fShownItems[index];
	SendMessage(SCI_BEGINUNDOACTION);
	SendMessage(SCI_SETTARGETRANGE, fCompletionStart, end);
	SendMessage(SCI_REPLACETARGET, item.text.size(), reinterpret_cast<sptr_t>(item.text.data()));
	SendMessage(SCI_GOTOPOS, fCompletionStart + item.text.size());
	SendMessage(SCI_ENDUNDOACTION);
}

} // namespace spyhop
