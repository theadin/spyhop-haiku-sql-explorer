// Tests of the real windows against a real MySQL or MariaDB server. Run them with tools/app-tests.sh.
#include <doctest/doctest.h>

#include <Clipboard.h>

#include <algorithm>
#include <string>

#include "app/MainWindow.h"
#include "app/connection/ServerConnection.h"
#include "app/editor/SqlEditor.h"
#include "app/grid/ResultGrid.h"
#include "app/support/TabPanel.h"
#include "app/workspace/LogViews.h"
#include "app/workspace/NavigatorView.h"
#include "app/workspace/ResultView.h"
#include "app/workspace/SqlTabView.h"
#include "app/workspace/WorkspaceView.h"
#include "tests/app/TestApp.h"

using namespace spyhop;

namespace {

const std::string kTenRows = "(SELECT 0 AS n UNION ALL SELECT 1 UNION ALL SELECT 2 UNION ALL SELECT 3 UNION ALL SELECT 4 "
	"UNION ALL SELECT 5 UNION ALL SELECT 6 UNION ALL SELECT 7 UNION ALL SELECT 8 UNION ALL SELECT 9)";


// A SELECT that returns ten million rows
std::string
EndlessSelect()
{
	std::string sql = "SELECT d0.n, 'some text to give the row a realistic size' AS filler FROM " + kTenRows + " AS d0";
	for (int i = 1; i < 7; i++)
		sql += " CROSS JOIN " + kTenRows + " AS d" + std::to_string(i);
	return sql;
}


ResultView*
ResultAt(SqlTabView* tab, int index)
{
	return dynamic_cast<ResultView*>(tab->Results()->ContentAt(index));
}


std::string
LastOutput(const OpenWorkspace& open)
{
	const std::vector<OutputView::Entry>& entries = open.workspace->Output()->Entries();
	return entries.empty() ? "" : entries.back().message;
}


// A folder or object below a parent, by its name on screen
const NavigatorNode*
FindRow(NavigatorView* navigator, const std::string& text, const std::string& schema = "")
{
	for (const NavigatorTree::Row& row : navigator->Tree().Rows()) {
		if (row.node != nullptr && row.text == text && (schema.empty() || row.node->schema == schema))
			return row.node;
	}
	return nullptr;
}


void
Expand(OpenWorkspace& open, const std::string& text, const std::string& schema = "")
{
	NavigatorView* navigator = open.workspace->Navigator();
	REQUIRE(open.WaitUntil([&] { return FindRow(navigator, text, schema) != nullptr; }));
	open.Do([&] {
		navigator->Tree().SetExpanded(*const_cast<NavigatorNode*>(FindRow(navigator, text, schema)), true);
		navigator->UpdateRows();
	});
}


std::string
ClipboardText()
{
	std::string text;
	if (be_clipboard->Lock()) {
		const void* data = nullptr;
		ssize_t size = 0;
		if (be_clipboard->Data()->FindData("text/plain", B_MIME_TYPE, &data, &size) == B_OK)
			text.assign(static_cast<const char*>(data), size);
		be_clipboard->Unlock();
	}
	return text;
}

} // namespace


TEST_CASE("Run: results, summary, output and history")
{
	OpenWorkspace open("run");
	open.Do([&] {
		CHECK(open.workspace->Tabs()->CountTabs() == 1);
		CHECK(open.Tab()->Title() == "SQL 1");
		CHECK(open.Tab()->Schema() == Server().profile.defaultSchema);
	});
	open.RunAll("SELECT 1 AS a, NULL AS b, 'text' AS c; SELECT 2 AS d");
	open.Do([&] {
		SqlTabView* tab = open.Tab();
		REQUIRE(tab->Results()->CountTabs() == 2);
		CHECK(tab->Results()->LabelAt(0) == "Result 1");
		CHECK(ResultAt(tab, 0)->Grid()->Result().RowCount() == 1);
		CHECK(ResultAt(tab, 0)->Grid()->DisplayText(0, 2) == "text");
		CHECK(ResultAt(tab, 0)->Summary().starts_with("1 row  •"));
		CHECK(open.workspace->Output()->Entries().size() == 2);
		CHECK(LastOutput(open).starts_with("1 row(s) returned"));
		REQUIRE(open.workspace->History()->Entries().size() == 2);
		CHECK(open.workspace->History()->Entries()[0].sql == "SELECT 2 AS d");
		CHECK(tab->Status() == "");
	});
	open.Shoot("run");

	// The next run replaces the results, but not a kept one
	open.Do([&] { ResultAt(open.Tab(), 0)->isKept = true; });
	open.RunAll("SELECT 3 AS e");
	open.Do([&] {
		REQUIRE(open.Tab()->Results()->CountTabs() == 2);
		CHECK(ResultAt(open.Tab(), 1)->Grid()->DisplayText(0, 0) == "3");
	});
	CHECK(open.questions.empty());
}


TEST_CASE("Run: an error stops the script and is shown")
{
	OpenWorkspace open("error");
	open.RunAll("SELECT 1; SELECT * FROM spyhop_no_such_table; SELECT 2");
	open.Do([&] {
		CHECK(open.Tab()->Results()->CountTabs() == 1);
		CHECK(open.workspace->Output()->Entries().size() == 2);
		CHECK(open.workspace->Output()->Entries().back().isError);
		CHECK(LastOutput(open).starts_with("Error 1146: "));
		CHECK(open.Tab()->Status().starts_with("Error 1146: "));
	});
}


TEST_CASE("Run: only the current statement, and USE moves the tab to another schema")
{
	OpenWorkspace open("current");
	open.Do([&] {
		open.Tab()->Editor()->SetSql("SELECT 1 AS first;\nSELECT 2 AS second;\nSELECT 3 AS third;");
		open.Tab()->Editor()->Select(25, 25);
		open.Tab()->ExecuteCurrent();
	});
	REQUIRE(open.WaitUntilIdle());
	open.Do([&] {
		REQUIRE(open.Tab()->Results()->CountTabs() == 1);
		CHECK(ResultAt(open.Tab(), 0)->Grid()->DisplayText(0, 0) == "2");
	});

	// USE is not a SELECT, so running the whole script asks first
	open.AnswerNext(1);
	open.RunAll("USE information_schema; SELECT DATABASE()");
	open.Do([&] {
		CHECK(open.Tab()->Schema() == "information_schema");
		CHECK(ResultAt(open.Tab(), 0)->Grid()->DisplayText(0, 0) == "information_schema");
		CHECK(open.questions.size() == 1);
	});
}


TEST_CASE("Run: rows show up while they arrive, and Stop keeps them")
{
	OpenWorkspace open("stop");

	// No row limit in this tab
	open.Do([&] {
		BMessage limit('slim');
		limit.AddInt32("limit", 0);
		open.Tab()->MessageReceived(&limit);
		open.Tab()->Editor()->SetSql(EndlessSelect());
		open.Tab()->ExecuteAll();
	});
	REQUIRE(open.WaitUntil([&] {
		ResultView* result = ResultAt(open.Tab(), 0);
		return result != nullptr && result->Summary().find("rows so far") != std::string::npos
			&& result->Grid()->Result().RowCount() > 5000;
	}));
	open.Do([&] {
		CHECK(open.Tab()->Status().find("rows") != std::string::npos);
		open.Tab()->Stop();
		CHECK(open.Tab()->Status() == "Stopping…");
	});
	REQUIRE(open.WaitUntilIdle(40));
	open.Do([&] {
		CHECK(ResultAt(open.Tab(), 0)->Grid()->Result().IsInterrupted());
		CHECK(ResultAt(open.Tab(), 0)->Summary().find("incomplete") != std::string::npos);
		CHECK(LastOutput(open).starts_with("Stopped."));
		CHECK(open.Tab()->Status() == "Stopped.");
	});
	open.Shoot("stopped");

	// The tab can go on
	open.RunAll("SELECT 5");
	open.Do([&] { CHECK(ResultAt(open.Tab(), 0)->Grid()->DisplayText(0, 0) == "5"); });
	open.Do([&] {
		BMessage limit('slim');
		limit.AddInt32("limit", 1000);
		open.Tab()->MessageReceived(&limit);
	});
}


TEST_CASE("Safety: changes without the primary key are asked about")
{
	ServerFixture fixture({ "CREATE TABLE spyhop_app_risky (id INT PRIMARY KEY, name VARCHAR(20))",
		"INSERT INTO spyhop_app_risky VALUES (1, 'one'), (2, 'two')" }, { "DROP TABLE spyhop_app_risky" });
	OpenWorkspace open("safety");

	// Cancel runs nothing
	open.AnswerNext(0);
	open.Do([&] {
		open.Tab()->Editor()->SetSql("DELETE FROM spyhop_app_risky WHERE name = 'one'");
		open.Tab()->ExecuteCurrent();
	});
	REQUIRE(open.WaitUntil([&] { return open.questions.size() == 1; }));
	CHECK(open.questions[0].find("may change more rows than intended") != std::string::npos);
	CHECK(fixture.Session().Query("SELECT COUNT(*) AS n FROM spyhop_app_risky").Text(0, "n") == "2");

	// With the whole key, the current statement runs without a question
	open.Do([&] {
		open.Tab()->Editor()->SetSql("DELETE FROM spyhop_app_risky WHERE id = 1");
		open.Tab()->ExecuteCurrent();
	});
	REQUIRE(open.WaitUntil([&] { return LastOutput(open) == "1 row(s) affected"; }));
	CHECK(open.questions.size() == 1);
	CHECK(fixture.Session().Query("SELECT COUNT(*) AS n FROM spyhop_app_risky").Text(0, "n") == "1");
}


TEST_CASE("Explain works on one statement and never runs a second one")
{
	OpenWorkspace open("explain");
	open.Do([&] {
		open.Tab()->Editor()->SetSql("SELECT * FROM information_schema.tables");
		open.Tab()->Explain();
	});
	REQUIRE(open.WaitUntil([&] { return !open.Tab()->IsRunning() && open.Tab()->Results()->CountTabs() == 1; }));

	open.AnswerNext(0);
	open.Do([&] {
		open.Tab()->Editor()->SetSql("SELECT 1; SELECT 2");
		open.Tab()->Editor()->Select(0, 18);
		open.Tab()->Explain();
		CHECK_FALSE(open.Tab()->IsRunning());
		REQUIRE(open.questions.size() == 1);
		CHECK(open.questions[0].find("one statement at a time") != std::string::npos);
	});
}


// tools/app-tests.sh runs the tests of this suite alone, because all programs share the clipboard
TEST_CASE("Grid: selection, sorting and copying" * doctest::test_suite("clipboard"))
{
	OpenWorkspace open("grid");
	open.RunAll("SELECT 2 AS n, 'b' AS t UNION ALL SELECT 10, 'a' UNION ALL SELECT 1, NULL");
	const std::string before = ClipboardText();
	open.Do([&] {
		ResultGrid* grid = ResultAt(open.Tab(), 0)->Grid();

		// Numbers sort as numbers
		grid->ToggleSort(0);
		CHECK(grid->DisplayText(0, 0) == "1");
		CHECK(grid->DisplayText(2, 0) == "10");
		grid->ToggleSort(0);
		CHECK(grid->DisplayText(0, 0) == "10");
		grid->ToggleSort(0);
		CHECK(grid->DisplayText(0, 0) == "2");

		grid->SelectAll();
		CHECK(grid->Selection().SelectedCellCount() == 6);
		CHECK(ResultAt(open.Tab(), 0)->Summary().find("6 cells selected") != std::string::npos);
		grid->Copy(true);
		CHECK(ClipboardText().starts_with("n\tt"));
	});
	open.Shoot("grid");

	// Give the user their clipboard back
	if (be_clipboard->Lock()) {
		be_clipboard->Clear();
		be_clipboard->Data()->AddData("text/plain", B_MIME_TYPE, before.data(), before.size());
		be_clipboard->Commit();
		be_clipboard->Unlock();
	}
}


TEST_CASE("Navigator: objects, filter, rows and definition")
{
	const std::string schema = *Server().profile.defaultSchema;
	ServerFixture fixture({ "CREATE TABLE spyhop_app_parent (id INT PRIMARY KEY, name VARCHAR(20)) ENGINE=InnoDB",
		"INSERT INTO spyhop_app_parent VALUES (1, 'one')",
		"CREATE VIEW spyhop_app_view AS SELECT id FROM spyhop_app_parent" },
		{ "DROP VIEW IF EXISTS spyhop_app_view", "DROP TABLE IF EXISTS spyhop_app_parent" });
	OpenWorkspace open("navigator");
	NavigatorView* navigator = open.workspace->Navigator();

	Expand(open, schema);
	Expand(open, "Tables", schema);
	Expand(open, "spyhop_app_parent", schema);
	Expand(open, "Views", schema);
	REQUIRE(open.WaitUntil([&] {
		return FindRow(navigator, "spyhop_app_view") != nullptr && FindRow(navigator, "name") != nullptr;
	}));
	open.Do([&] {
		CHECK(FindRow(navigator, "id")->isPrimaryKey);
		CHECK(FindRow(navigator, "spyhop_app_parent")->detail == "InnoDB");

		// The schema of the tab is bold
		for (const NavigatorTree::Row& row : navigator->Tree().Rows())
			CHECK(row.isBold == (row.node != nullptr && row.level == 0 && row.text == schema));
	});
	open.Shoot("navigator");

	// The filter hides what does not match
	open.Do([&] {
		navigator->Tree().SetFilter(NameFilter("app_view"));
		CHECK(FindRow(navigator, "spyhop_app_parent") == nullptr);
		CHECK(FindRow(navigator, "spyhop_app_view") != nullptr);
		navigator->Tree().SetFilter(NameFilter(""));

		// A double click on a table shows its rows in a new tab
		navigator->onInvoked(*FindRow(navigator, "spyhop_app_parent"));
	});
	REQUIRE(open.WaitUntil([&] { return !open.Tab()->IsRunning() && open.Tab()->Results()->CountTabs() == 1; }));
	open.Do([&] {
		CHECK(open.workspace->Tabs()->CountTabs() == 2);
		CHECK(ResultAt(open.Tab(), 0)->Grid()->DisplayText(0, 1) == "one");
		open.workspace->ShowDefinition(*FindRow(navigator, "spyhop_app_view"));
	});

	// The definition is a window of its own
	BWindow* definition = FindWindow(schema + ".spyhop_app_view");
	REQUIRE(definition != nullptr);
	REQUIRE(definition->Lock());
	const std::string sql = dynamic_cast<SqlEditor*>(definition->FindView("sql"))->Text();
	definition->Quit();
	CHECK(sql.starts_with("CREATE"));
	CHECK(sql.find("spyhop_app_view") != std::string::npos);
}


TEST_CASE("Navigator: Drop shows the SQL first, and runs only when it is accepted")
{
	const std::string schema = *Server().profile.defaultSchema;
	ServerFixture fixture({ "CREATE TABLE spyhop_app_drop (id INT PRIMARY KEY)" }, { "DROP TABLE IF EXISTS spyhop_app_drop" });
	OpenWorkspace open("drop");
	NavigatorView* navigator = open.workspace->Navigator();
	Expand(open, schema);
	Expand(open, "Tables", schema);
	REQUIRE(open.WaitUntil([&] { return FindRow(navigator, "spyhop_app_drop") != nullptr; }));

	const auto tableCount = [&] {
		return fixture.Session().Query("SELECT COUNT(*) AS n FROM information_schema.tables WHERE table_schema = ? "
			"AND table_name = 'spyhop_app_drop'", { schema }).Text(0, "n");
	};
	open.Do([&] { open.workspace->DropObject(*FindRow(navigator, "spyhop_app_drop")); });
	REQUIRE(open.reviews.size() == 1);
	CHECK(open.reviews[0] == "DROP TABLE `" + schema + "`.`spyhop_app_drop`;");
	snooze(300000);
	CHECK(tableCount() == "1");

	open.reviewAnswer = 1;
	open.Do([&] { open.workspace->DropObject(*FindRow(navigator, "spyhop_app_drop")); });
	REQUIRE(open.WaitUntil([&] { return FindRow(navigator, "spyhop_app_drop") == nullptr; }));
	CHECK(tableCount() == "0");
	open.Do([&] { CHECK(LastOutput(open) == "Done."); });
}


TEST_CASE("Editor: suggestions come from the server's names")
{
	ServerFixture fixture({ "CREATE TABLE spyhop_app_words (word_id INT PRIMARY KEY, word_text VARCHAR(20))" },
		{ "DROP TABLE spyhop_app_words" });
	OpenWorkspace open("completion");
	SqlEditor* editor = open.Tab()->Editor();

	// The names are read in the background, so the list is asked for until they are there
	const auto suggest = [&](const std::string& text, const std::string& expected) {
		return open.WaitUntil([&] {
			editor->SetSql(text);
			editor->Select(text.size(), text.size());
			editor->ShowCompletions();
			const std::vector<CompletionItem>& items = editor->ShownCompletions();
			return editor->IsCompletionShown() && std::any_of(items.begin(), items.end(),
				[&](const CompletionItem& item) { return item.text == expected; });
		});
	};
	REQUIRE(suggest("SELECT * FROM spyhop_app_w", "spyhop_app_words"));
	REQUIRE(suggest("SELECT * FROM spyhop_app_words AS w WHERE w.", "word_text"));
	open.Shoot("suggestions");
	open.Do([&] {
		const std::vector<CompletionItem>& items = editor->ShownCompletions();
		const auto found = std::find_if(items.begin(), items.end(),
			[](const CompletionItem& item) { return item.text == "word_text"; });
		editor->AcceptCompletion(found - items.begin());
		CHECK(editor->Text() == "SELECT * FROM spyhop_app_words AS w WHERE w.word_text");
		CHECK_FALSE(editor->IsCompletionShown());

		editor->ToggleComment();
		CHECK(editor->Text().starts_with("#SELECT"));
		editor->ToggleComment();
		CHECK(editor->Text().starts_with("SELECT"));
	});
}


TEST_CASE("Session: the SQL tabs come back, and closing one with text asks")
{
	{
		OpenWorkspace open("session");
		open.Do([&] {
			open.Tab()->Editor()->InsertAtCaret("SELECT 'first'");
			open.workspace->AddTab("SELECT 'second'");
			CHECK(open.Tab()->Title() == "SQL 2");
			open.workspace->AddTab();
			open.workspace->Tabs()->Select(1);
		});
	}
	OpenWorkspace open("session");
	open.Do([&] {
		REQUIRE(open.workspace->Tabs()->CountTabs() == 3);
		CHECK(open.workspace->Tabs()->Selection() == 1);
		CHECK(open.Tab()->Editor()->Text() == "SELECT 'second'");
		CHECK(open.Tab()->Schema() == Server().profile.defaultSchema);

		// An empty tab closes at once; text is asked about
		open.workspace->CloseTab(2);
		CHECK(open.workspace->Tabs()->CountTabs() == 2);
		CHECK(open.questions.empty());
	});
	open.AnswerNext(0);
	open.Do([&] { open.workspace->CloseTab(1); });
	CHECK(open.workspace->Tabs()->CountTabs() == 2);
	open.AnswerNext(1);
	open.Do([&] { open.workspace->CloseTab(1); });
	CHECK(open.workspace->Tabs()->CountTabs() == 1);
	CHECK(open.questions.size() == 2);

	// The number after the highest one is used next
	open.Do([&] { CHECK(open.workspace->AddTab()->Title() == "SQL 4"); });
}
