// Tests of the export, the snippets and the tips in the real windows
#include <doctest/doctest.h>

#include <Button.h>
#include <TextControl.h>
#include <TextView.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "app/AppServices.h"
#include "app/editor/SqlEditor.h"
#include "app/grid/ResultGrid.h"
#include "app/snippets/SnippetsView.h"
#include "app/support/TabPanel.h"
#include "app/workspace/LogViews.h"
#include "app/workspace/ResultView.h"
#include "app/workspace/SqlTabView.h"
#include "app/workspace/WorkspaceView.h"
#include "tests/app/TestApp.h"
#include "tests/app/WindowPicture.h"
#include "tests/core/TempFolder.h"

using namespace spyhop;
using ResultExporter::Format;

namespace {

ResultView*
ResultAt(OpenWorkspace& open, int index)
{
	return dynamic_cast<ResultView*>(open.Tab()->Results()->ContentAt(index));
}


std::string
ReadFile(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
}


// Exports the first result and waits until the output log tells about it
void
Export(OpenWorkspace& open, const std::filesystem::path& path, Format format)
{
	const auto entryCount = [&] { return open.workspace->Output()->Entries().size(); };
	size_t before = 0;
	open.Do([&] {
		before = entryCount();
		ResultGrid* grid = ResultAt(open, 0)->Grid();
		open.Tab()->ExportTo(path, std::make_shared<const ResultExporter::Job>(
			ResultExporter::Job{ grid->Edits(), grid->DataRows(), format, "copy" }));
	});
	CHECK(open.WaitUntil([&] { return entryCount() > before; }));
}


// Fills in the window of a snippet and presses a button
void
FillSnippet(const std::string& title, const std::string& name, const std::string& tag, const std::string& sql,
	const char* button, const std::string& picture = "")
{
	BWindow* window = FindWindow(title);
	REQUIRE(window != nullptr);
	window->Lock();
	dynamic_cast<BTextControl*>(window->FindView("name"))->SetText(name.c_str());
	dynamic_cast<BTextControl*>(window->FindView("tag"))->SetText(tag.c_str());
	dynamic_cast<SqlEditor*>(window->FindView("content"))->SetSql(sql);
	const char* folder = std::getenv("SPYHOP_TEST_SHOTS");
	if (folder != nullptr && !picture.empty())
		CHECK(SaveDialogPicture(window, std::string(folder) + "/" + picture + ".png"));
	dynamic_cast<BButton*>(window->FindView(button))->Invoke();
	window->Unlock();
}


std::string
ShownNames(const SnippetsView* view)
{
	std::string names;
	for (const Snippet& snippet : view->Shown())
		names += (names.empty() ? "" : ", ") + snippet.name;
	return names;
}

} // namespace


TEST_CASE("Export: a result is written as CSV, JSON and INSERT, in the order on screen")
{
	const TempFolder folder;
	OpenWorkspace open("export");
	open.RunAll("SELECT 1 AS id, 'a,b' AS name, x'00ff' AS data UNION ALL SELECT 2, NULL, x'' UNION ALL SELECT 3, 'ü', NULL");
	open.Do([&] {
		CHECK(dynamic_cast<BButton*>(ResultAt(open, 0)->FindView("export"))->IsEnabled());
		ResultAt(open, 0)->Grid()->ToggleSort(0);
		ResultAt(open, 0)->Grid()->ToggleSort(0);

		// A hidden column is exported too
		ResultAt(open, 0)->Grid()->SetFilter("name", true);
	});

	Export(open, folder.Path() / "a.csv", Format::Csv);
	CHECK(ReadFile(folder.Path() / "a.csv") == "id,name,data\r\n3,ü,NULL\r\n2,NULL,\r\n1,\"a,b\",0x00FF\r\n");
	Export(open, folder.Path() / "a.json", Format::Json);
	CHECK(ReadFile(folder.Path() / "a.json").starts_with("[\n  {\n    \"id\": 3,\n    \"name\": \"ü\",\n    \"data\": null\n  },"));
	Export(open, folder.Path() / "a.sql", Format::Insert);
	CHECK(ReadFile(folder.Path() / "a.sql") == "INSERT INTO `copy` (`id`, `name`, `data`) VALUES\n  (3, 'ü', NULL),\n"
		"  (2, NULL, ''),\n  (1, 'a,b', 0x00FF);\n");
	open.Do([&] { CHECK(open.workspace->Output()->Entries().back().message == "3 row(s) exported."); });

	// A folder that does not exist
	open.AnswerNext(0);
	Export(open, folder.Path() / "missing" / "a.csv", Format::Csv);
	open.Do([&] { CHECK(open.workspace->Output()->Entries().back().isError); });
	CHECK(open.WaitUntil([&] { return open.questions.size() == 1; }));
	open.Shoot("export");
}

TEST_CASE("Export: the INSERT statements load into a table and give the same rows")
{
	ServerFixture fixture({ "CREATE TABLE spyhop_app_export (n BIGINT UNSIGNED, d DECIMAL(20,5), t VARCHAR(100), b VARBINARY(20), "
		"f BIT(5), at DATETIME(3), y YEAR, r DOUBLE) ENGINE=InnoDB",
		"CREATE TABLE spyhop_app_import LIKE spyhop_app_export",
		"INSERT INTO spyhop_app_export VALUES (18446744073709551615, -1.5, 'it''s \"x\" \\\\ ü\\r\\n\\0z', x'00ff27', b'101', "
		"'2026-12-23 10:11:12.123', 2026, 1.5e-7), (0, NULL, '', '', NULL, NULL, NULL, NULL)" },
		{ "DROP TABLE spyhop_app_import", "DROP TABLE spyhop_app_export" });
	const TempFolder folder;
	OpenWorkspace open("export insert");
	open.RunAll("SELECT * FROM spyhop_app_export");
	open.Do([&] {
		ResultGrid* grid = ResultAt(open, 0)->Grid();
		open.Tab()->ExportTo(folder.Path() / "a.sql", std::make_shared<const ResultExporter::Job>(
			ResultExporter::Job{ grid->Edits(), grid->DataRows(), Format::Insert, "spyhop_app_import" }));
	});
	CHECK(open.WaitUntil([&] { return open.workspace->Output()->Entries().back().message == "2 row(s) exported."; }));
	fixture.Session().Query(ReadFile(folder.Path() / "a.sql"));
	CHECK(fixture.Session().Query("SELECT COUNT(*) AS c FROM spyhop_app_export AS a JOIN spyhop_app_import AS b ON a.n <=> b.n "
		"AND a.d <=> b.d AND BINARY a.t <=> BINARY b.t AND a.b <=> b.b AND a.f <=> b.f AND a.at <=> b.at AND a.y <=> b.y "
		"AND a.r <=> b.r").Text(0, "c") == "2");
}

TEST_CASE("Snippets: added, found, changed, inserted and deleted")
{
	OpenWorkspace open("snippets");
	SnippetsView* view = open.workspace->Snippets();
	open.Do([&] {
		open.workspace->SideTabs()->Select(1);
		for (const Snippet& snippet : std::vector<Snippet>(AppServices::Get().snippets.All()))
			AppServices::Get().snippets.Remove(snippet.id);
	});

	// A name is needed
	open.AnswerNext(0);
	std::thread opener([&] { open.Do([&] { view->Add(); }); });
	FillSnippet("New Snippet", " ", "", "SELECT 1", "ok");
	CHECK(WaitUntil(FindWindow("New Snippet"), [&] { return open.questions.size() == 1; }));
	FillSnippet("New Snippet", "Orders", "Shop", "SELECT * FROM orders\nWHERE id = 1", "ok", "snippet-dialog");
	opener.join();

	// A search that would hide the new one ends
	open.Do([&] {
		CHECK(view->Selected()->name == "Orders");
		view->SetFilter("orders", "Shop");
	});
	std::thread second([&] { open.Do([&] { view->Add(); }); });
	FillSnippet("New Snippet", "Kill", "Admin", "KILL 5", "ok");
	second.join();
	open.Do([&] {
		CHECK(ShownNames(view) == "Kill, Orders");
		CHECK(view->Selected()->name == "Kill");
		view->SetFilter("", "Admin");
		CHECK(ShownNames(view) == "Kill");
		view->SetFilter("where", "");
		CHECK(ShownNames(view) == "Orders");
		view->SetFilter("", "");
		view->Select(view->Shown()[1].id);

		// It replaces the selection, and nothing is run
		SqlEditor* editor = open.Tab()->Editor();
		editor->SetSql("before X after");
		editor->Select(7, 8);
		view->InsertSelected();
		CHECK(editor->Text() == "before SELECT * FROM orders\nWHERE id = 1 after");
		editor->SendMessage(SCI_UNDO);
		CHECK(editor->Text() == "before X after");
		editor->SetSql("");
		view->onOpenInNewTab(view->Selected()->content);
		CHECK(open.workspace->Tabs()->CountTabs() == 2);
		CHECK(open.Tab()->Editor()->Text() == "SELECT * FROM orders\nWHERE id = 1");
	});
	open.Shoot("snippets");

	std::thread editing([&] { open.Do([&] { view->EditSelected(); }); });
	FillSnippet("Edit Snippet", "All orders", "Shop", "SELECT 2", "ok");
	editing.join();
	open.Do([&] {
		CHECK(ShownNames(view) == "All orders, Kill");
		CHECK(view->Selected()->content == "SELECT 2");
	});
	std::thread cancelled([&] { open.Do([&] { view->EditSelected(); }); });
	FillSnippet("Edit Snippet", "x", "", "x", "cancel");
	cancelled.join();
	open.AnswerNext(1);
	open.Do([&] {
		view->DeleteSelected();
		CHECK(ShownNames(view) == "Kill");
	});
}

TEST_CASE("Tips: a statement that reads the whole table")
{
	const std::string digits = "(SELECT 0 AS n UNION ALL SELECT 1 UNION ALL SELECT 2 UNION ALL SELECT 3 UNION ALL SELECT 4 "
		"UNION ALL SELECT 5 UNION ALL SELECT 6 UNION ALL SELECT 7 UNION ALL SELECT 8 UNION ALL SELECT 9)";
	ServerFixture fixture({ "CREATE TABLE spyhop_app_tips (id INT AUTO_INCREMENT PRIMARY KEY, status VARCHAR(20), "
		"code VARCHAR(20), KEY idx_code (code)) ENGINE=InnoDB",
		"INSERT INTO spyhop_app_tips (status, code) SELECT CONCAT('s', a.n), CONCAT(a.n, b.n, c.n, d.n) FROM " + digits
			+ " AS a CROSS JOIN " + digits + " AS b CROSS JOIN " + digits + " AS c CROSS JOIN (SELECT 1 AS n UNION SELECT 2 UNION "
			"SELECT 3) AS d", "ANALYZE TABLE spyhop_app_tips" }, { "DROP TABLE spyhop_app_tips" });
	OpenWorkspace open("tips");
	open.Do([&] {
		open.Tab()->Editor()->SetSql("SELECT id FROM spyhop_app_tips WHERE status = 's1' ORDER BY RAND();");
		open.Tab()->Tips();
		CHECK(open.Tab()->IsBusy());
	});
	BWindow* window = FindWindow("Query Tips");
	REQUIRE(window != nullptr);
	window->Lock();
	const std::string text = dynamic_cast<BTextView*>(window->FindView("tips"))->Text();
	CAPTURE(text);
	CHECK(text.find("CREATE INDEX `idx_spyhop_app_tips_status") != std::string::npos);
	CHECK(text.find("could not") == std::string::npos);
	CHECK(dynamic_cast<BButton*>(window->FindView("copy"))->IsEnabled());
	if (const char* folder = std::getenv("SPYHOP_TEST_SHOTS"))
		CHECK(SaveDialogPicture(window, std::string(folder) + "/tips.png"));
	window->Quit();

	// What only the column's type tells
	CHECK(open.WaitUntilIdle());
	open.Do([&] {
		open.Tab()->Editor()->SetSql("SELECT id FROM spyhop_app_tips WHERE code = 123");
		open.Tab()->Tips();
	});
	BWindow* typeWindow = FindWindow("Query Tips");
	REQUIRE(typeWindow != nullptr);
	typeWindow->Lock();
	CHECK(std::string(dynamic_cast<BTextView*>(typeWindow->FindView("tips"))->Text())
		.find("spyhop_app_tips.code is text but compared with a number") != std::string::npos);
	typeWindow->Quit();

	// Nothing to improve, and a statement that gets no tips
	CHECK(open.WaitUntilIdle());
	open.Do([&] {
		CHECK(open.Tab()->Results()->CountTabs() == 0);
		open.Tab()->Editor()->SetSql("SELECT id FROM spyhop_app_tips WHERE id = 5");
		open.Tab()->Tips();
	});
	BWindow* second = FindWindow("Query Tips");
	REQUIRE(second != nullptr);
	second->Lock();
	CHECK(std::string(dynamic_cast<BTextView*>(second->FindView("tips"))->Text()).starts_with("No problems found."));
	second->Quit();
	open.AnswerNext(0);
	open.Do([&] {
		open.Tab()->Editor()->SetSql("INSERT INTO spyhop_app_tips (id) VALUES (1)");
		open.Tab()->Tips();
		CHECK(open.questions.size() == 1);
		CHECK_FALSE(open.Tab()->IsBusy());
	});
}
