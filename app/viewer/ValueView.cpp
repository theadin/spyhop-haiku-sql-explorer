#include "app/viewer/ValueView.h"

#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <StringView.h>

#include "app/editor/CodeView.h"
#include "app/grid/ResultGrid.h"
#include "app/support/TabPanel.h"
#include "app/support/TaskQueue.h"
#include "app/support/ViewTools.h"
#include "app/support/Worker.h"
#include "app/viewer/PictureView.h"
#include "core/text/ByteSize.h"
#include "core/text/NumberText.h"
#include "core/viewer/HexDump.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageHeader = 'vhdr';

constexpr char kChangesLabel[] = "Changes";


std::chrono::sys_seconds
Now()
{
	return std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
}

} // namespace


// A tab with a line of text and the content below it, which is hidden when there is none
class ViewerPage : public BGroupView {
public:
	ViewerPage(const char* name, BView* control = nullptr)
		:
		BGroupView(name, B_VERTICAL, 0),
		fHasControl(control != nullptr),
		fTop(new BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING)),
		fLine(new BStringView("page text", "")),
		fContent(new BGroupView("page content", B_VERTICAL, 0))
	{
		fLine->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
		fLine->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		fLine->SetTruncation(B_TRUNCATE_END);
		fTop->GroupLayout()->SetInsets(B_USE_SMALL_SPACING, 4, B_USE_SMALL_SPACING, 4);
		if (control != nullptr)
			fTop->AddChild(control);
		fTop->AddChild(fLine);
		AddChild(fTop);
		AddChild(fContent);

		// Keeps the line at the top while the content is hidden
		GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue(), 0.001f);
	}

	// A summary with the content, or a message alone
	void Show(const std::string& text, bool hasContent)
	{
		fText = text;
		fLine->SetText(text.c_str());
		fLine->SetToolTip(text.empty() ? nullptr : text.c_str());
		SetShown(fTop, fHasControl || !text.empty());
		SetShown(fContent, hasContent);
	}

	// The content is made when it is needed. The same kind of view is used again.
	template<typename View>
	View* Content(const char* name)
	{
		View* view = dynamic_cast<View*>(fContent->ChildAt(0));
		if (view == nullptr) {
			view = new View(name);
			Replace(view);
		}
		return view;
	}

	void Replace(BView* view)
	{
		if (BView* old = fContent->ChildAt(0)) {
			old->RemoveSelf();
			delete old;
		}
		fContent->AddChild(view);
	}

	const std::string& Text() const { return fText; }

	// What the content was made from, so it is not made again each time the tab is selected
	std::shared_ptr<const void> source;

private:
	const bool fHasControl;
	std::string fText;
	BGroupView* fTop;
	BStringView* fLine;
	BGroupView* fContent;
};


ValueView::ValueView(const std::string& text, bool isEditable)
	:
	BGroupView("value", B_VERTICAL, 0),
	fOriginal(text),
	fIsEditable(isEditable),
	fTabs(new TabPanel("value tabs"))
{
	fTextView = new CodeView("value text", !isEditable);
	fTextView->SetContent(text);
	fHeaderBox = new BCheckBox("csv header", "First line is header", new BMessage(kMessageHeader));
	fJsonPage = new ViewerPage("json");
	fXmlPage = new ViewerPage("xml");
	fCsvPage = new ViewerPage("csv", fHeaderBox);
	fDecodePage = new ViewerPage("decode");
	fTabs->AddTab(fTextView, "Text", false);
	fTabs->AddTab(fJsonPage, "JSON", false);
	fTabs->AddTab(fXmlPage, "XML", false);
	fTabs->AddTab(fCsvPage, "CSV", false);
	fTabs->AddTab(fDecodePage, "Decode", false);
	if (isEditable) {
		fChangesPage = new ViewerPage("changes");
		fTabs->AddTab(fChangesPage, kChangesLabel, false);

		// A star in the title says that the text is different now
		fTextView->onModified = [this] {
			const bool isSame = LineDiff::HasSameLines(fOriginal, fTextView->Text());
			fTabs->SetLabel(fTabs->IndexOf(fChangesPage), std::string(kChangesLabel) + (isSame ? "" : " *"));
		};
	}
	AddChild(fTabs);
	fTabs->onSelected = [this](int) { ShowSelectedPage(); };
}


ValueView::ValueView(const std::string& bytes)
	:
	BGroupView("value", B_VERTICAL, 0),
	fOriginal(bytes),
	fIsBinary(true),
	fTabs(new TabPanel("value tabs"))
{
	// A picture is shown first
	if (!PictureFormat(bytes).empty()) {
		fImagePage = new ViewerPage("image");
		fImagePage->Show("Reading the picture…", false);
		fTabs->AddTab(fImagePage, "Image", false);
	}
	fHexPage = new ViewerPage("hex");
	fHexPage->Show("Working…", false);
	fTabs->AddTab(fHexPage, "Hex", false);
	fTabs->Select(0);
	AddChild(fTabs);
}


void
ValueView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	if (fIsStarted)
		return;
	fIsStarted = true;
	fTasks = std::make_shared<TaskQueue>(BMessenger(this));
	if (fIsBinary) {
		LoadBytes();
		return;
	}

	// Text that looks like something is worked on at once, so the tab is ready when the user selects it
	fHeaderBox->SetTarget(this);
	fTabs->Select(0);
	if (CellTextAnalysis::MightBeSomething(fOriginal))
		Analyze(fOriginal);
}


void
ValueView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case TaskQueue::kMessageRunTasks:
			fTasks->RunAll();
			break;
		case kMessageHeader:
			fCsvPage->source = nullptr;
			ShowSelectedPage();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


std::string
ValueView::Text() const
{
	return fTextView != nullptr ? fTextView->Text() : "";
}


const std::string&
ValueView::PageText() const
{
	static const std::string kNone;
	const ViewerPage* page = dynamic_cast<ViewerPage*>(fTabs->SelectedContent());
	return page != nullptr ? page->Text() : kNone;
}


void
ValueView::FocusText()
{
	if (fTextView != nullptr)
		fTextView->MakeFocus();
}


// #pragma mark - Text


void
ValueView::Analyze(const std::string& text)
{
	fAnalyzingText = text;
	fRunningCount++;
	RunInBackground([this, tasks = fTasks, text, original = fOriginal, isEditable = fIsEditable] {
		const auto findings = std::make_shared<Findings>();
		findings->text = text;
		findings->analysis = CellTextAnalysis::Analyze(text, Now());
		if (isEditable)
			findings->changes = LineDiff::Compute(original, text);

		// Dropped when the view is gone, or when the text was changed again
		tasks->Post([this, findings] {
			fRunningCount--;
			if (fAnalyzingText != findings->text)
				return;
			fAnalyzingText.reset();
			fFindings = findings;
			ShowSelectedPage();
		});
	});
}


void
ValueView::ShowSelectedPage()
{
	ViewerPage* page = dynamic_cast<ViewerPage*>(fTabs->SelectedContent());
	if (page == nullptr || fIsBinary || fTasks == nullptr)
		return;

	// The page is for the text as it is now
	const std::string text = Text();
	if (fFindings == nullptr || fFindings->text != text) {
		page->Show("Working…", false);
		if (fAnalyzingText != text)
			Analyze(text);
		return;
	}
	if (page == fJsonPage)
		ShowFormatted(page, fFindings->analysis.json, "Not valid JSON: the text is not a JSON object or array.");
	else if (page == fXmlPage)
		ShowFormatted(page, fFindings->analysis.xml, "Not valid XML: the text does not start with a tag.");
	else if (page == fCsvPage)
		ShowCsv();
	else if (page == fDecodePage)
		ShowDecoded();
	else if (page == fChangesPage)
		ShowChanges();
}


void
ValueView::ShowFormatted(ViewerPage* page, const FormattedText& formatted, const std::string& otherwise)
{
	if (!formatted.text) {
		page->Show(formatted.error.value_or(otherwise), false);
		return;
	}
	if (page->source != fFindings) {
		page->Content<CodeView>("formatted")->SetContent(*formatted.text, formatted.spans);
		page->source = fFindings;
	}
	page->Show("", true);
}


void
ValueView::ShowCsv()
{
	const std::optional<CsvTable>& table = fFindings->analysis.csv;
	fHeaderBox->SetEnabled(table.has_value());
	if (!table) {
		fCsvPage->Show("Not valid CSV: it needs at least 2 lines with the same number of fields, separated by commas, "
			"semicolons or tabs.", false);
		return;
	}
	if (fCsvPage->source == fFindings)
		return;
	const std::shared_ptr<ResultSet> rows = table->ToResultSet(fHeaderBox->Value() == B_CONTROL_ON);
	ResultGrid* grid = new ResultGrid(rows);
	fCsvPage->Replace(grid);
	grid->SetComplete();
	fCsvPage->source = fFindings;
	fCsvPage->Show(NumberText::WithThousands(rows->RowCount()) + (rows->RowCount() == 1 ? " row, " : " rows, ")
		+ std::to_string(rows->ColumnCount()) + " columns, " + table->SeparatorName() + " separated", true);
}


void
ValueView::ShowDecoded()
{
	const std::optional<DecodedValue>& decoded = fFindings->analysis.decoded;
	if (!decoded) {
		fDecodePage->Show("Nothing to decode: the text is not a JWT, URL-encoded text or Base64.", false);
		return;
	}
	if (fDecodePage->source == fFindings)
		return;
	fDecodePage->source = fFindings;
	if (!decoded->picture.empty()) {
		fDecodePage->Show(decoded->summary, true);
		LoadPicture(fDecodePage, fDecodePage->Content<PictureView>("picture"), decoded->picture, "");
		return;
	}
	fDecodePage->Content<CodeView>("decoded")->SetContent(decoded->text, decoded->spans);
	fDecodePage->Show(decoded->summary, true);
}


void
ValueView::ShowChanges()
{
	const LineDiff& changes = *fFindings->changes;
	if (changes.HasChanges() && fChangesPage->source != fFindings) {
		fChangesPage->Content<CodeView>("lines")->SetContent(changes.text, {}, changes.lineKinds);
		fChangesPage->source = fFindings;
	}
	fChangesPage->Show(changes.Summary(), changes.HasChanges());
}


// #pragma mark - Bytes


void
ValueView::LoadBytes()
{
	fRunningCount++;
	RunInBackground([this, tasks = fTasks, bytes = fOriginal] {
		const auto dump = std::make_shared<HexDump>(HexDump::Format(bytes));
		tasks->Post([this, dump] {
			fRunningCount--;
			fHexPage->Content<CodeView>("bytes")->SetContent(dump->text, dump->spans);
			fHexPage->Show(ByteSize::Format(dump->totalByteCount) + (dump->IsCut()
				? "; the first " + ByteSize::FormatShort(dump->shownByteCount) + " is shown" : ""), true);
		});
	});
	if (fImagePage != nullptr)
		LoadPicture(fImagePage, fImagePage->Content<PictureView>("picture"), fOriginal, PictureFormat(fOriginal));
}


void
ValueView::LoadPicture(ViewerPage* page, PictureView* view, const std::string& bytes, const std::string& format)
{
	// The page may show something else by the time the picture was read
	const std::shared_ptr<const void> source = page->source;
	fRunningCount++;
	RunInBackground([this, tasks = fTasks, page, view, bytes, format, source] {
		const std::shared_ptr<BBitmap> picture = PictureView::Read(bytes);
		tasks->Post([this, page, view, byteCount = bytes.size(), format, source, picture] {
			fRunningCount--;
			if (page->source != source)
				return;
			if (picture == nullptr) {
				page->Show(format.empty() ? "The picture could not be read."
					: "The bytes start like a " + format + " picture, but it could not be read.", false);
				return;
			}
			view->SetPicture(picture);
			if (!format.empty()) {
				const BRect bounds = picture->Bounds();
				page->Show(format + ", " + NumberText::WithThousands(bounds.IntegerWidth() + 1) + " × "
					+ NumberText::WithThousands(bounds.IntegerHeight() + 1) + " pixels, " + ByteSize::Format(byteCount), true);
			}
		});
	});
}

} // namespace spyhop
