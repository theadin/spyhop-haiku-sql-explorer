// Tests of the export and import pages in the real windows
#include <doctest/doctest.h>

#include <CheckBox.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>

#include "app/dump/ExportPage.h"
#include "app/dump/ImportPage.h"
#include "app/grid/EditTable.h"
#include "app/workspace/NavigatorView.h"
#include "app/workspace/WorkspaceView.h"
#include "tests/app/TestApp.h"
#include "tests/core/TempFolder.h"

using namespace spyhop;

namespace {

template<typename Page>
Page*
OpenPage(OpenWorkspace& open, AdminPageKind kind)
{
	Page* page = nullptr;
	open.Do([&] { page = dynamic_cast<Page*>(open.workspace->OpenAdminPage(kind)); });
	REQUIRE(page != nullptr);
	CHECK(open.WaitUntil([&] { return !page->IsBusy(); }));
	return page;
}


std::string
ReadAll(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	std::ostringstream text;
	text << file.rdbuf();
	return text.str();
}

} // namespace


TEST_CASE("Dump pages: a table is exported, dropped and imported")
{
	const std::string schema = *Server().profile.defaultSchema;
	const ServerFixture fixture({ "DROP VIEW IF EXISTS app_dump_view", "DROP TABLE IF EXISTS app_dump",
			"CREATE TABLE app_dump (id INT PRIMARY KEY, name VARCHAR(50))", "INSERT INTO app_dump VALUES (1, 'one'), (2, 'it''s')",
			"CREATE VIEW app_dump_view AS SELECT name FROM app_dump" },
		{ "DROP VIEW IF EXISTS app_dump_view", "DROP TABLE IF EXISTS app_dump" });
	const TempFolder folder;
	const std::string path = (folder.Path() / "dump.sql").string();
	OpenWorkspace open("dump");
	ExportPage* page = OpenPage<ExportPage>(open, AdminPageKind::Export);
	const auto waitForJob = [&](JobPage* job) { CHECK(open.WaitUntil([&] { return !job->IsRunning(); })); };

	// Nothing is ticked yet
	open.AnswerNext(0);
	open.Do([&] {
		page->Start();
		CHECK_FALSE(page->IsRunning());
		CHECK(std::find(page->Schemas().begin(), page->Schemas().end(), "information_schema") == page->Schemas().end());

		// Ticking the schema ticks its tables
		const auto place = std::find(page->Schemas().begin(), page->Schemas().end(), schema);
		REQUIRE(place != page->Schemas().end());
		const int row = static_cast<int>(place - page->Schemas().begin());
		page->SchemaTable()->Select(row, 1);
		page->SchemaTable()->Toggle(row, 0);
		CHECK(page->ObjectTable()->RowCount() >= 2);
		CHECK(page->ObjectTable()->isChecked(0, 0));
		page->SchemaTable()->Toggle(row, 0);
		CHECK_FALSE(page->ObjectTable()->isChecked(0, 0));
		page->ChooseObject(schema, "app_dump", true);
		page->ChooseObject(schema, "app_dump_view", true);
		CHECK(page->SchemaTable()->textOf(row, 2).starts_with("2 of "));
		page->SetPath(path);
	});

	// The table gets its size when the window is laid out, which happens a moment later
	CHECK(open.WaitUntil([&] { return page->ObjectTable()->Bounds().Height() > 100; }));
	open.Shoot("dump-export");
	open.Do([&] {
		page->Start();
		CHECK(page->IsRunning());
		CHECK(open.workspace->UnsavedWork().find("export that is running") != std::string::npos);
	});
	waitForJob(page);
	CHECK(open.questions.size() == 1);
	const std::string script = ReadAll(path);
	open.Do([&] { CHECK(page->Status() == "Done: 2 object(s) with 2 row(s) written to " + path); });
	CHECK(script.find("(2, 'it\\'s')") != std::string::npos);
	CHECK(script.find("CREATE TABLE `app_dump`") < script.find("VIEW `app_dump_view`"));

	// The file is not replaced without asking
	open.AnswerNext(0);
	open.Do([&] {
		page->Start();
		CHECK_FALSE(page->IsRunning());
	});
	CHECK(open.questions.size() == 2);

	// Import what was dropped
	DbSession session(Server().profile, Server().password);
	session.Query("DROP VIEW app_dump_view");
	session.Query("DROP TABLE app_dump");
	ImportPage* importPage = OpenPage<ImportPage>(open, AdminPageKind::Import);
	open.AnswerNext(1);
	open.Do([&] {
		importPage->SetPath(path);
		importPage->Start();
	});
	waitForJob(importPage);
	open.Do([&] {
		CHECK(importPage->Status().starts_with("Done: "));
		CHECK(importPage->Status().ends_with(" 0 error(s)."));
		CHECK(importPage->Errors().empty());
	});
	CHECK(session.Query("SELECT GROUP_CONCAT(name ORDER BY name) AS N FROM app_dump_view").Text(0, "N") == "it's,one");
}


TEST_CASE("Dump pages: errors of a script are listed, and Stop ends it")
{
	const ServerFixture fixture({ "DROP TABLE IF EXISTS app_import", "CREATE TABLE app_import (id INT PRIMARY KEY)" },
		{ "DROP TABLE IF EXISTS app_import" });
	const TempFolder folder;
	const std::string path = (folder.Path() / "script.sql").string();
	std::ofstream(path) << "INSERT INTO app_import VALUES (1);\nINSERT INTO app_import VALUES (1);\nINSERT INTO app_import VALUES (2);";
	OpenWorkspace open("import");
	ImportPage* page = OpenPage<ImportPage>(open, AdminPageKind::Import);
	const auto run = [&](int answer) {
		open.AnswerNext(answer);
		open.Do([&] {
			page->SetPath(path);
			page->Start();
		});
	};

	// Cancel runs nothing
	run(0);
	open.Do([&] { CHECK_FALSE(page->IsRunning()); });

	run(1);
	CHECK(open.WaitUntil([&] { return !page->IsRunning(); }));
	open.Do([&] {
		CHECK(page->Status().starts_with("Stopped at an error: 1 statement(s) run, 1 error(s)."));
		CHECK(page->Errors().find("Duplicate") != std::string::npos);
	});
	open.Shoot("dump-import");

	// The same script, going on after errors
	open.Do([&] { page->SetStopOnError(false); });
	run(1);
	CHECK(open.WaitUntil([&] { return !page->IsRunning(); }));
	open.Do([&] { CHECK(page->Status() == "Done: 1 statement(s) run, 2 error(s)."); });

	// Stop, and closing the tab while it runs
	std::ofstream(path) << "DO SLEEP(20);\nDO SLEEP(20);\nINSERT INTO app_import VALUES (3);";
	run(1);
	snooze(700000);
	open.AnswerNext(0);
	open.Do([&] {
		CHECK(page->IsRunning());
		bool isClosed = false;
		page->AskToClose([&] { isClosed = true; });
		CHECK_FALSE(isClosed);
		page->Stop();
	});
	CHECK(open.WaitUntil([&] { return !page->IsRunning(); }));
	open.Do([&] {
		CAPTURE(page->Status());
		CHECK(page->Status().starts_with("Stopped by you: "));
	});

	// Stop while it is still connecting
	run(1);
	open.Do([&] { page->Stop(); });
	CHECK(open.WaitUntil([&] { return !page->IsRunning(); }));
	open.Do([&] {
		CAPTURE(page->Status());
		CHECK(page->Status().starts_with("Stopped by you: "));
	});
	DbSession session(Server().profile, Server().password);
	CHECK(session.Query("SELECT COUNT(*) AS N FROM app_import").Text(0, "N") == "2");

	// A file that is not there
	open.AnswerNext(0);
	open.Do([&] {
		page->SetPath("/boot/home/no such file.sql");
		page->Start();
		CHECK_FALSE(page->IsRunning());
	});
}
