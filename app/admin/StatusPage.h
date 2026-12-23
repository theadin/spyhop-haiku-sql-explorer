#pragma once

#include "app/admin/AdminPage.h"
#include "core/admin/StatusHistory.h"

class BTextControl;

namespace spyhop {

class ChartView;
class RecordList;

// How busy the server is: a few charts and numbers that change while the page is open, and all counters below them
class StatusPage : public AdminPage {
public:
	explicit StatusPage(const std::shared_ptr<ServerConnection>& connection);

	void SetFilter(const std::string& text);

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

	// ---- For the tests ----

	const StatusHistory& History() const { return fHistory; }
	RecordList* Counters() const { return fCounters; }
	ChartView* QueriesChart() const { return fQueriesChart; }

protected:
	void Load() override;

private:
	BStringView* AddNumber(BGroupLayout* row, const char* label);
	void ShowCounters();

	StatusHistory fHistory;
	ChartView* fQueriesChart;
	ChartView* fReceivedChart;
	ChartView* fSentChart;
	ChartView* fThreadsChart;
	BStringView* fUptime;
	BStringView* fRunningThreads;
	BStringView* fConnections;
	BStringView* fMaxConnections;
	BStringView* fSlowQueries;
	BStringView* fHitRate;
	BTextControl* fFilter;
	RecordList* fCounters;
};

} // namespace spyhop
