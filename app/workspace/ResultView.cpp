#include "app/workspace/ResultView.h"

#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>

#include <cstdio>
#include <ctime>

#include "app/grid/ResultGrid.h"
#include "app/support/FindBar.h"
#include "app/support/Question.h"
#include "app/support/ViewTools.h"
#include "app/viewer/ValueWindow.h"
#include "core/grid/GridCellText.h"
#include "core/text/ByteSize.h"
#include "core/text/NumberText.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageAddRow = 'radd';
constexpr uint32 kMessageDeleteRows = 'rdel';
constexpr uint32 kMessageDiscard = 'rdis';
constexpr uint32 kMessageApply = 'rapp';
constexpr uint32 kMessageFilter = 'rflt';
constexpr uint32 kMessagePreviousColumn = 'rprv';
constexpr uint32 kMessageNextColumn = 'rnxt';
constexpr uint32 kMessageExport = 'rexp';

} // namespace


ResultView::ResultView(const std::shared_ptr<ResultSet>& result, const std::string& sql)
	:
	BGroupView("result", B_VERTICAL, 0),
	fResult(result),
	fSql(sql),
	fGrid(new ResultGrid(result)),
	fEditInfoView(new BStringView("edit info", "")),
	fEditButtons(new BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING)),
	fAddButton(new BButton("add", "Add row", new BMessage(kMessageAddRow))),
	fDeleteButton(new BButton("delete", "Delete rows", new BMessage(kMessageDeleteRows))),
	fDiscardButton(new BButton("discard", "Discard", new BMessage(kMessageDiscard))),
	fApplyButton(new BButton("apply", "Apply changes…", new BMessage(kMessageApply))),
	fFindBar(new FindBar()),
	fExportButton(new BButton("export", "Export…", new BMessage(kMessageExport))),
	fSummaryView(new BStringView("summary", "")),
	fFilterBox(new BTextControl("column filter", "Columns:", "", nullptr)),
	fOnlyMatchingBox(new BCheckBox("only matching", "Only matching", new BMessage(kMessageFilter))),
	fPreviousColumnButton(new BButton("previous column", "Previous", new BMessage(kMessagePreviousColumn))),
	fNextColumnButton(new BButton("next column", "Next", new BMessage(kMessageNextColumn))),
	fFilterStatus(new BStringView("filter status", ""))
{
	fFilterBox->SetModificationMessage(new BMessage(kMessageFilter));
	fFilterBox->SetExplicitMinSize(BSize(170, B_SIZE_UNSET));
	fFilterBox->SetExplicitMaxSize(BSize(260, B_SIZE_UNSET));
	fFilterBox->SetToolTip("Part of a column name. Several parts with commas or blanks between them find any of them.");
	fOnlyMatchingBox->SetValue(B_CONTROL_ON);
	fOnlyMatchingBox->SetToolTip("On: other columns are hidden. Off: they stay, and Enter goes to the next column that matches.");
	fExportButton->SetToolTip("Writes all rows and columns to a file");
	fExportButton->SetEnabled(false);
	fSummaryView->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
	fSummaryView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fSummaryView->SetTruncation(B_TRUNCATE_END);
	fEditInfoView->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
	fEditInfoView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fEditInfoView->SetTruncation(B_TRUNCATE_END);
	fDeleteButton->SetToolTip("Marks the rows with selected cells; they are deleted when the changes are applied");
	fApplyButton->SetToolTip("Shows the SQL for all changes, and runs it when you agree");
	for (BButton* button : { fAddButton, fDeleteButton, fDiscardButton, fApplyButton })
		fEditButtons->AddChild(button);
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.SetInsets(B_USE_SMALL_SPACING, 3, B_USE_SMALL_SPACING, 3)
			.Add(fEditInfoView)
			.Add(fEditButtons)
		.End()
		.Add(fFindBar)
		.Add(fGrid)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.SetInsets(B_USE_SMALL_SPACING, 3, B_USE_SMALL_SPACING, 3)
			.Add(fSummaryView)
			.Add(fFilterStatus)
			.Add(fPreviousColumnButton)
			.Add(fNextColumnButton)
			.Add(fFilterBox)
			.Add(fOnlyMatchingBox)
			.Add(fExportButton)
		.End();
	fEditButtons->Hide();
	fFindBar->Hide();
	fPreviousColumnButton->Hide();
	fNextColumnButton->Hide();
	fGrid->onSelectionChanged = [this] {
		UpdateSummary();
		fDeleteButton->SetEnabled(!fIsLocked && fGrid->Selection().HasSelection());
	};
	fGrid->onEdited = [this] { UpdateEditing(); };
	fGrid->onValueRefused = [this](const std::string& message) { SetEditInfo(message); };
	fGrid->onCellInvoked = [this](int row, int column) { ShowValue(row, column); };

	// The find bar
	fGrid->onFindChanged = [this] { fFindBar->SetStatus(fGrid->Find().StatusText(), fGrid->Find().HasError()); };
	fFindBar->onTextChanged = [this](const std::string& text) { fGrid->Find().SetText(text); };
	fFindBar->onOptionsChanged = [this](const TextSearch::Options& options) { fGrid->Find().SetOptions(options); };
	fFindBar->onStep = [this](bool isForward) { fGrid->Find().Step(isForward); };
	fFindBar->onClose = [this] { CloseFind(); };
	UpdateSummary();
}


void
ResultView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	for (BButton* button : { fAddButton, fDeleteButton, fDiscardButton, fApplyButton })
		button->SetTarget(this);
	for (BButton* button : { fPreviousColumnButton, fNextColumnButton, fExportButton })
		button->SetTarget(this);
	fFilterBox->SetTarget(this);
	fOnlyMatchingBox->SetTarget(this);

	// Enter goes to the grid, or to the next column that matches. Escape clears the box, and then leaves it.
	fFilterBox->TextView()->AddFilter(new KeyFilter([this](char key, bool hasShift) {
		if (key != B_ENTER && key != B_ESCAPE)
			return false;
		UpdateFilter();
		if (key == B_ESCAPE && fGrid->Filter().IsActive()) {
			fFilterBox->SetText("");
			UpdateFilter();
		} else if (key == B_ENTER && fGrid->Filter().CanStep()) {
			fGrid->StepFilter(!hasShift);
			UpdateFilter();
		} else {
			fGrid->MakeFocus();
		}
		return true;
	}));
}


void
ResultView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageAddRow:
			fGrid->AddRow();
			break;
		case kMessageDeleteRows:
			fGrid->DeleteSelectedRows();
			break;
		case kMessageDiscard:
			fGrid->EndEdit();
			if (PendingCount() > 0 && Question::Confirm("Discard Changes", "Discard the changes of "
					+ NumberText::WithThousands(PendingCount()) + " row(s)? They have not been saved.", "Discard")) {
				fGrid->DiscardEdits();
			}
			break;
		case kMessageFilter:
			UpdateFilter();
			break;
		case kMessagePreviousColumn:
		case kMessageNextColumn:
			fGrid->StepFilter(message->what == kMessageNextColumn);
			UpdateFilter();
			break;
		case kMessageApply:
			// An open text box belongs to the changes
			fGrid->EndEdit();
			if (PendingCount() > 0 && onApply)
				onApply();
			break;
		case kMessageExport:
			ShowExportMenu();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
ResultView::SetPlan(EditableResult plan)
{
	const std::string info = plan.IsEditable() ? "Editing " + plan.schema + "." + plan.table
		: "Read-only: " + *plan.readOnlyReason;
	fGrid->SetPlan(std::move(plan));
	SetEditInfo(info);
	UpdateEditing();
}


void
ResultView::SetLocked(bool isLocked)
{
	fIsLocked = isLocked;
	fGrid->SetLocked(isLocked);
	UpdateEditing();
}


int
ResultView::PendingCount() const
{
	return fGrid->Edits().PendingCount();
}


void
ResultView::UpdateEditing()
{
	const EditableResult& plan = fGrid->Edits().Plan();
	if (plan.IsEditable() == fEditButtons->IsHidden(fEditButtons))
		plan.IsEditable() ? fEditButtons->Show() : fEditButtons->Hide();
	const int count = PendingCount();
	fApplyButton->SetLabel(count == 0 ? "Apply changes…"
		: ("Apply changes (" + NumberText::WithThousands(count) + ")…").c_str());
	fAddButton->SetEnabled(!fIsLocked);
	fDeleteButton->SetEnabled(!fIsLocked && fGrid->Selection().HasSelection());
	fDiscardButton->SetEnabled(!fIsLocked && count > 0);
	fApplyButton->SetEnabled(!fIsLocked && count > 0);
	UpdateSummary();
}


void
ResultView::SetEditInfo(const std::string& text)
{
	fEditInfo = text;
	fEditInfoView->SetText(text.c_str());
}


// #pragma mark - Finding cells and columns


void
ResultView::OpenFind()
{
	SetShown(fFindBar, true);
	fFindBar->Set(fGrid->Find().Text(), fGrid->Find().Options());
	fGrid->OpenFind();
	fFindBar->FocusText();
}


void
ResultView::StepFind(bool isForward)
{
	if (fGrid->Find().IsOpen())
		fGrid->Find().Step(isForward);
	else
		OpenFind();
}


void
ResultView::CloseFind()
{
	fGrid->Find().Close();
	SetShown(fFindBar, false);
	fGrid->MakeFocus();
}


void
ResultView::FocusFilter()
{
	fFilterBox->MakeFocus();
	fFilterBox->TextView()->SelectAll();
}


void
ResultView::UpdateFilter()
{
	// The message of the box also arrives after the app changed its text
	const std::string text = fFilterBox->Text();
	const bool isOnlyMatching = fOnlyMatchingBox->Value() == B_CONTROL_ON;
	if (text != fGrid->Filter().Text() || isOnlyMatching != fGrid->Filter().IsOnlyMatching())
		fGrid->SetFilter(text, isOnlyMatching);
	fFilterStatus->SetText(fGrid->Filter().StatusText().c_str());
	for (BButton* button : { fPreviousColumnButton, fNextColumnButton })
		SetShown(button, fGrid->Filter().CanStep());
	UpdateSummary();
}


ResultView::Look
ResultView::CurrentLook() const
{
	GridFind& find = fGrid->Find();
	return { fGrid->Filter().Text(), fGrid->Filter().IsOnlyMatching(), find.Text(), find.Options(), find.IsOpen() };
}


void
ResultView::SetLook(const Look& look)
{
	fFilterBox->SetText(look.filterText.c_str());
	fOnlyMatchingBox->SetValue(look.isOnlyMatching ? B_CONTROL_ON : B_CONTROL_OFF);
	UpdateFilter();
	fGrid->Find().SetText(look.findText);
	fGrid->Find().SetOptions(look.findOptions);
	fFindBar->Set(look.findText, look.findOptions);
	if (look.isFindOpen) {
		SetShown(fFindBar, true);
		fGrid->OpenFind();
	}
}


void
ResultView::ShowValue(int row, int column)
{
	const ResultColumn info = fGrid->Column(column);
	const CellValue value = fGrid->Value(row, column);
	if (info.kind == ValueKind::Binary && value) {
		ValueWindow::ShowBytes(Window(), "Value: " + info.name + " (binary, " + ByteSize::FormatShort(value->size()) + ")",
			std::string(*value));
		return;
	}
	if (!fGrid->CanEdit(row, column)) {
		ValueWindow::ShowText(Window(), "Value: " + info.name + (value ? "" : " (NULL)"),
			value ? GridCellText::ClipboardText(value, info) : "");
		return;
	}

	// As in the grid, a value that was not changed is no edit, so NULL stays NULL
	const std::string text = CellInput::EditText(value, info);
	const std::optional<std::string> edited
		= ValueEditWindow::Edit(Window(), "Edit value: " + info.name + (value ? "" : " (NULL)"), text);
	if (edited && *edited != text)
		fGrid->SetText(row, column, *edited);
}


void
ResultView::ShowExportMenu()
{
	BPopUpMenu menu("export", false, false);
	menu.AddItem(new BMenuItem("CSV…", nullptr));
	menu.AddItem(new BMenuItem("JSON…", nullptr));
	menu.AddItem(new BMenuItem("INSERT statements…", nullptr));
	const BMenuItem* chosen = menu.Go(fExportButton->ConvertToScreen(fExportButton->Bounds().LeftBottom()));
	if (chosen != nullptr && onExport)
		onExport(static_cast<ResultExporter::Format>(menu.IndexOf(const_cast<BMenuItem*>(chosen))));
}


void
ResultView::Update()
{
	fGrid->Update();
	UpdateSummary();
}


void
ResultView::Finish(const StatementResult& result)
{
	// How the time was spent: on the statement, and on the rows
	fIsFinished = true;
	char times[80];
	if (const std::optional<Seconds> fetchTime = result.FetchTime()) {
		std::snprintf(times, sizeof(times), "query %.3f s, fetch %.3f s", result.executeTime->count(), fetchTime->count());
	} else {
		std::snprintf(times, sizeof(times), "%.3f s", result.duration.count());
	}
	fTimes = times;
	fReadTime = std::chrono::system_clock::now();
	fGrid->SetComplete();
	fExportButton->SetEnabled(true);
	UpdateSummary();
}


void
ResultView::SetRestored(std::chrono::system_clock::time_point readTime)
{
	fIsFinished = true;
	fReadTime = readTime;

	// The rows on the server may be others by now
	const std::time_t seconds = std::chrono::system_clock::to_time_t(readTime);
	std::tm local{};
	localtime_r(&seconds, &local);
	char text[40];
	std::strftime(text, sizeof(text), "read on %Y-%m-%d at %H:%M", &local);
	fTimes = text;
	fGrid->Update();
	fGrid->SetComplete();
	fExportButton->SetEnabled(true);
	SetPlan(EditableResult::ReadOnly("these rows are from the last time. Run the statement again for current ones."));
}


void
ResultView::UpdateSummary()
{
	// The rows, and why there may be more of them on the server
	const int rowCount = fResult->RowCount();
	fSummary = NumberText::WithThousands(rowCount) + (rowCount == 1 ? " row" : " rows");
	if (!fIsFinished)
		fSummary += " so far";
	else if (fResult->IsInterrupted())
		fSummary += " received before it ended, the result is incomplete";
	else if (fResult->IsTruncated())
		fSummary += " (row limit reached, there may be more)";
	fSummary += "  •  " + ByteSize::FormatShort(fResult->ByteCount());
	if (!fTimes.empty())
		fSummary += "  •  " + fTimes;

	const int64_t selectedCount = fGrid->Selection().SelectedCellCount();
	if (selectedCount > 1)
		fSummary += "  •  " + NumberText::WithThousands(selectedCount) + " cells selected";
	fSummaryView->SetText(fSummary.c_str());
}

} // namespace spyhop
