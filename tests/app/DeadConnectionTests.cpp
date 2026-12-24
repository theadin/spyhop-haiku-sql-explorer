// The app after a while without use, when the connections have died without a sign
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>

#include "app/connection/ServerConnection.h"
#include "app/designer/TableDesignerView.h"
#include "app/support/TabPanel.h"
#include "app/workspace/LogViews.h"
#include "app/workspace/SqlTabView.h"
#include "app/workspace/WorkspaceView.h"
#include "tests/app/TestApp.h"
#include "tests/db/SilentRelay.h"

using namespace spyhop;

TEST_CASE("Dead connection: a query and the table designer connect again")
{
	const ServerFixture fixture({ "CREATE TABLE spyhop_app_dead (id INT PRIMARY KEY)" }, { "DROP TABLE spyhop_app_dead" });
	SilentRelay relay(Server().profile);
	TestServer server = Server();
	server.profile = relay.Profile();
	OpenWorkspace open("dead", server);
	open.RunAll("SELECT 1");

	// Both connections die: that of the tab and that for the schemas. The second one may still be reading names at this moment,
	// and then it takes longer until the app gives up on it. Otherwise it is tested first, once some seconds have passed.
	relay.SilenceOld();
	std::this_thread::sleep_for(std::chrono::seconds(6));
	TableDesignerView* designer = nullptr;
	open.Do([&] {
		open.Tab()->RunQuery("SELECT 2 AS two");
		CHECK(open.Tab()->Status() == "Checking the connection…");
	});
	SqlTabView* tab = open.Tab();
	open.Do([&] { designer = open.workspace->OpenDesigner(*Server().profile.defaultSchema, "spyhop_app_dead"); });

	const bigtime_t start = system_time();
	CHECK(open.WaitUntil([&] { return !tab->IsBusy(); }, 20));
	CHECK(open.WaitUntil([&] { return !designer->IsBusy(); }, 45));
	MESSAGE("the designer was ready after " << (system_time() - start) / 1000 << " ms");
	open.Do([&] {
		CHECK(tab->Status() == "");
		CHECK(tab->Results()->CountTabs() == 1);
		CHECK(designer->Design().table.columns.size() == 1);

		// The tab says that its session is a new one
		const std::vector<OutputView::Entry>& entries = open.workspace->Output()->Entries();
		CHECK(std::any_of(entries.begin(), entries.end(),
			[](const OutputView::Entry& entry) { return entry.message.find("reconnected") != std::string::npos; }));
		CHECK_FALSE(entries.back().isError);
	});
	CHECK(open.questions.empty());
}


TEST_CASE("Dead connection: a question whose answer never comes is asked again")
{
	SilentRelay relay(Server().profile);
	TestServer server = Server();
	server.profile = relay.Profile();
	OpenWorkspace open("dead question", server);

	// Shared, because the thread of the connection could outlive a test that failed
	struct State {
		std::atomic<bool> hasStarted{ false };
		std::string answer;
		std::string version;
		std::atomic<bool> isDone{ false };
	};
	const auto state = std::make_shared<State>();

	// The connection for the schemas dies while the server works on the first question. The second one has to wait for it,
	// like the table designer would.
	open.workspace->Connection().Post([state](ServerConnection& connection) {
		state->hasStarted = true;
		state->answer = connection.Source().Query("SELECT SLEEP(2) AS a, 'here' AS b", {}).Text(0, "b");
	});
	open.workspace->Connection().Post([state](ServerConnection& connection) {
		state->version = MetadataService(connection.Source()).GetServerVersion();
		state->isDone = true;
	});
	REQUIRE(open.WaitUntil([&] { return state->hasStarted.load(); }));
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
	relay.SilenceOld();

	const bigtime_t start = system_time();
	REQUIRE(open.WaitUntil([&] { return state->isDone.load(); }, 45));
	MESSAGE("answered after " << (system_time() - start) / 1000 << " ms");
	CHECK(state->answer == "here");
	CHECK(state->version != "");
}
