#include "app/editor/CodeView.h"

#include <Scintilla.h>

#include <algorithm>
#include <utility>

#include "app/AppServices.h"
#include "app/editor/EditorStyle.h"
#include "app/support/Colours.h"

namespace spyhop {

namespace {

// The first style for coloured text; style 0 is for the rest
constexpr int kFirstStyle = 1;

// Marks of whole lines in a comparison
constexpr int kAddedMarker = 0;
constexpr int kRemovedMarker = 1;

// Wrapping the lines of a longer text takes too long
constexpr size_t kMaxWrappedLength = 512 * 1024;


rgb_color
ColourOf(CodeColor color)
{
	switch (color) {
		case CodeColor::Bracket:
			return EditorStyle::Function();
		case CodeColor::PropertyName:
		case CodeColor::XmlElement:
			return EditorStyle::Keyword();
		case CodeColor::XmlAttribute:
			return EditorStyle::Name();
		case CodeColor::String:
			return EditorStyle::String();
		case CodeColor::Number:
		case CodeColor::Literal:
			return EditorStyle::Number();
		case CodeColor::Punctuation:
			return Colours::Dimmed();
		case CodeColor::Comment:
			return EditorStyle::Comment();
	}
	return ui_color(B_DOCUMENT_TEXT_COLOR);
}

} // namespace


CodeView::CodeView(const char* name, bool isReadOnly)
	:
	BScintillaView(name, 0, true, true, B_NO_BORDER)
{
	SendMessage(SCI_SETCODEPAGE, SC_CP_UTF8);
	SendMessage(SCI_SETEOLMODE, SC_EOL_LF);
	SendMessage(SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
	SendMessage(SCI_SETMARGINWIDTHN, 1, 0);
	SendMessage(SCI_SETSCROLLWIDTH, 100);
	SendMessage(SCI_SETSCROLLWIDTHTRACKING, 1);
	for (const int marker : { kAddedMarker, kRemovedMarker })
		SendMessage(SCI_MARKERDEFINE, marker, SC_MARK_BACKGROUND);
	SetColours();
	if (isReadOnly)
		SendMessage(SCI_SETREADONLY, 1);
}


void
CodeView::SetContent(std::string_view text, const std::vector<ColorSpan>& spans, const std::vector<LineDiff::Kind>& lineKinds)
{
	// A read-only view also refuses text from the app
	fIsSettingText = true;
	const bool isReadOnly = SendMessage(SCI_GETREADONLY) != 0;
	SendMessage(SCI_SETREADONLY, 0);
	SendMessage(SCI_CLEARALL);
	SendMessage(SCI_MARKERDELETEALL, -1);
	SendMessage(SCI_SETWRAPMODE, !isReadOnly && text.size() <= kMaxWrappedLength ? SC_WRAP_WORD : SC_WRAP_NONE);
	SendMessage(SCI_APPENDTEXT, text.size(), reinterpret_cast<sptr_t>(text.data()));

	// The colours, as one style for each byte
	if (!spans.empty()) {
		std::string styles(text.size(), '\0');
		for (const ColorSpan& span : spans)
			std::fill_n(styles.begin() + span.start, span.length, static_cast<char>(kFirstStyle + static_cast<int>(span.color)));
		SendMessage(SCI_STARTSTYLING, 0);
		SendMessage(SCI_SETSTYLINGEX, styles.size(), reinterpret_cast<sptr_t>(styles.data()));
	}
	for (size_t line = 0; line < lineKinds.size(); line++) {
		if (lineKinds[line] != LineDiff::Kind::Unchanged)
			SendMessage(SCI_MARKERADD, line, lineKinds[line] == LineDiff::Kind::Added ? kAddedMarker : kRemovedMarker);
	}

	SizeMargin();
	SendMessage(SCI_EMPTYUNDOBUFFER);
	SendMessage(SCI_GOTOPOS, 0);
	SendMessage(SCI_SETREADONLY, isReadOnly);
	fIsSettingText = false;
}


std::string
CodeView::Text()
{
	const size_t length = SendMessage(SCI_GETLENGTH);
	std::string text(length + 1, '\0');
	SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<sptr_t>(text.data()));
	text.resize(length);
	return text;
}


void
CodeView::AllAttached()
{
	BScintillaView::AllAttached();
	SetColours();
	EditorStyle::MakeFonts(*this);
	SizeMargin();
}


void
CodeView::SizeMargin()
{
	// Wide enough for the largest line number
	const std::string largest = "_" + std::to_string(std::max<sptr_t>(SendMessage(SCI_GETLINECOUNT), 99));
	SendMessage(SCI_SETMARGINWIDTHN, 0,
		SendMessage(SCI_TEXTWIDTH, STYLE_LINENUMBER, reinterpret_cast<sptr_t>(largest.c_str())));
}


void
CodeView::MessageReceived(BMessage* message)
{
	// The user chose other colours in the Appearance preferences
	if (message->what == B_COLORS_UPDATED)
		SetColours();
	BScintillaView::MessageReceived(message);
}


void
CodeView::NotificationReceived(SCNotification* notification)
{
	if (notification->nmhdr.code == SCN_MODIFIED && !fIsSettingText && onModified
		&& (notification->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) != 0) {
		onModified();
	}
	BScintillaView::NotificationReceived(notification);
}


void
CodeView::SetColours()
{
	EditorStyle::SetBase(*this, AppServices::Get().settings.editorFontSize);
	for (int color = 0; color <= static_cast<int>(CodeColor::Comment); color++) {
		SendMessage(SCI_STYLESETFORE, kFirstStyle + color,
			EditorStyle::SciColour(ColourOf(static_cast<CodeColor>(color))));
	}
	SendMessage(SCI_MARKERSETBACK, kAddedMarker, EditorStyle::SciColour(Colours::Added()));
	SendMessage(SCI_MARKERSETBACK, kRemovedMarker, EditorStyle::SciColour(Colours::Deleted()));
}

} // namespace spyhop
