#include "app/workspace/ResultView.h"

#include <Button.h>
#include <LayoutBuilder.h>
#include <StringView.h>

#include <cstdio>

#include "app/grid/ResultGrid.h"
#include "app/support/Question.h"
#include "core/text/ByteSize.h"
#include "core/text/NumberText.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageAddRow = 'radd';
constexpr uint32 kMessageDeleteRows = 'rdel';
constexpr uint32 kMessageDiscard = 'rdis';
constexpr uint32 kMessageApply = 'rapp';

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
	fSummaryView(new BStringView("summary", ""))
{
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
		.Add(fGrid)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(B_USE_SMALL_SPACING, 3, B_USE_SMALL_SPACING, 3)
			.Add(fSummaryView)
		.End();
	fEditButtons->Hide();
	fGrid->onSelectionChanged = [this] {
		UpdateSummary();
		fDeleteButton->SetEnabled(!fIsLocked && fGrid->Selection().HasSelection());
	};
	fGrid->onEdited = [this] { UpdateEditing(); };
	fGrid->onValueRefused = [this](const std::string& message) { SetEditInfo(message); };
	UpdateSummary();
}


void
ResultView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	for (BButton* button : { fAddButton, fDeleteButton, fDiscardButton, fApplyButton })
		button->SetTarget(this);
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
		case kMessageApply:
			// An open text box belongs to the changes
			fGrid->EndEdit();
			if (PendingCount() > 0 && onApply)
				onApply();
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
	fGrid->SetComplete();
	UpdateSummary();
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
