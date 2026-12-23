#include "app/workspace/ResultView.h"

#include <LayoutBuilder.h>
#include <StringView.h>

#include <cstdio>

#include "app/grid/ResultGrid.h"
#include "core/text/ByteSize.h"
#include "core/text/NumberText.h"

namespace spyhop {

ResultView::ResultView(const std::shared_ptr<ResultSet>& result, const std::string& sql)
	:
	BGroupView("result", B_VERTICAL, 0),
	fResult(result),
	fSql(sql),
	fGrid(new ResultGrid(result)),
	fSummaryView(new BStringView("summary", ""))
{
	fSummaryView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fSummaryView->SetTruncation(B_TRUNCATE_END);
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fGrid)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(B_USE_SMALL_SPACING, 3, B_USE_SMALL_SPACING, 3)
			.Add(fSummaryView)
		.End();
	fGrid->onSelectionChanged = [this] { UpdateSummary(); };
	UpdateSummary();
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
