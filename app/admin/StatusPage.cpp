#include "app/admin/StatusPage.h"

#include <LayoutBuilder.h>
#include <StringView.h>
#include <TextControl.h>

#include <cmath>

#include "app/admin/ChartView.h"
#include "app/admin/RecordList.h"
#include "core/model/NameFilter.h"
#include "core/text/ByteSize.h"
#include "core/text/NumberText.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageFilter = 'sflt';


std::string
RateText(double value)
{
	return NumberText::Fixed(value, value < 100 ? 1 : 0) + " /s";
}


std::string
TrafficText(double value)
{
	return ByteSize::FormatShort(static_cast<uint64_t>(std::llround(value))) + "/s";
}


std::string
CountText(double value)
{
	return NumberText::WithThousands(static_cast<uint64_t>(std::llround(value)));
}

} // namespace


StatusPage::StatusPage(const std::shared_ptr<ServerConnection>& connection)
	:
	AdminPage(TitleOf(AdminPageKind::Status), connection, Refresh::Automatic),
	fQueriesChart(new ChartView("Queries per second", RateText)),
	fReceivedChart(new ChartView("Received by the server", TrafficText)),
	fSentChart(new ChartView("Sent by the server", TrafficText)),
	fThreadsChart(new ChartView("Threads connected", CountText)),
	fFilter(new BTextControl("filter", "All counters:", "", nullptr)),
	fCounters(new RecordList("counters", { { "Name", 360 }, { "Value", 260 } }))
{
	BStringView* version = new BStringView("version", ("Server version: " + connection->ServerVersion()).c_str());
	version->SetTruncation(B_TRUNCATE_END);
	version->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
	Bar()->AddChild(version);

	BGroupView* numbers = new BGroupView(B_HORIZONTAL, B_USE_BIG_SPACING);
	fUptime = AddNumber(numbers->GroupLayout(), "Uptime");
	fRunningThreads = AddNumber(numbers->GroupLayout(), "Threads running");
	fConnections = AddNumber(numbers->GroupLayout(), "Connections since start");
	fMaxConnections = AddNumber(numbers->GroupLayout(), "Most connections at once");
	fSlowQueries = AddNumber(numbers->GroupLayout(), "Slow queries");
	fHitRate = AddNumber(numbers->GroupLayout(), "Buffer pool hit rate");
	fHitRate->SetToolTip("How many reads of InnoDB pages needed no disk");
	numbers->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());

	fFilter->SetModificationMessage(new BMessage(kMessageFilter));
	fFilter->SetExplicitMaxSize(BSize(420, B_SIZE_UNSET));
	BLayoutBuilder::Group<>(Content()->GroupLayout())
		.AddGroup(B_HORIZONTAL, 6)
			.Add(fQueriesChart)
			.Add(fReceivedChart)
			.Add(fSentChart)
			.Add(fThreadsChart)
		.End()
		.Add(numbers)
		.AddGroup(B_HORIZONTAL)
			.Add(fFilter)
			.AddGlue()
		.End()
		.Add(fCounters, 10);
}


BStringView*
StatusPage::AddNumber(BGroupLayout* row, const char* label)
{
	// A small label with the number in bold below it
	BGroupView* group = new BGroupView(B_VERTICAL, 0);
	BStringView* labelView = new BStringView("label", label);
	BStringView* number = new BStringView(label, "—");
	number->SetFont(be_bold_font);
	group->AddChild(labelView);
	group->AddChild(number);
	row->AddView(group);
	return number;
}


void
StatusPage::AttachedToWindow()
{
	AdminPage::AttachedToWindow();
	fFilter->SetTarget(this);
}


void
StatusPage::MessageReceived(BMessage* message)
{
	if (message->what == kMessageFilter)
		ShowCounters();
	else
		AdminPage::MessageReceived(message);
}


void
StatusPage::SetFilter(const std::string& text)
{
	fFilter->SetText(text.c_str());
	ShowCounters();
}


void
StatusPage::Load()
{
	// The time belongs to the answer, however long it waits for the window
	using Reading = std::pair<ServerValues, double>;
	Ask<Reading>(
		[](QuerySource& source) {
			ServerValues values = ServerAdmin::ReadStatus(source);
			return Reading(std::move(values), system_time() / 1000000.0);
		},
		[this](Reading reading) {
			fHistory.Add(reading.first, reading.second);
			fQueriesChart->SetSeries(fHistory.QueriesPerSecond());
			fReceivedChart->SetSeries(fHistory.BytesReceivedPerSecond());
			fSentChart->SetSeries(fHistory.BytesSentPerSecond());
			fThreadsChart->SetSeries(fHistory.ConnectedThreads());

			const auto show = [this](BStringView* view, const char* counter) {
				view->SetText(NumberText::WithThousands(static_cast<uint64_t>(fHistory.Number(counter))).c_str());
			};
			fUptime->SetText(fHistory.UptimeText().c_str());
			show(fRunningThreads, "Threads_running");
			show(fConnections, "Connections");
			show(fMaxConnections, "Max_used_connections");
			show(fSlowQueries, "Slow_queries");
			const std::optional<double> hitRate = fHistory.BufferPoolHitRate();
			fHitRate->SetText(hitRate ? (NumberText::Fixed(*hitRate, 2) + " %").c_str() : "—");
			ShowCounters();
		});
}


void
StatusPage::ShowCounters()
{
	const NameFilter filter(fFilter->Text());
	std::vector<RecordList::Record> records;
	for (const auto& [name, value] : fHistory.Values()) {
		if (filter.Matches(name))
			records.push_back({ name, { name, value } });
	}
	fCounters->SetRecords(records);
}

} // namespace spyhop
