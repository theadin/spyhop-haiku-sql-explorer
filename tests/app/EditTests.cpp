// Tests of editing results and of manual commit in the real windows, against a real MySQL or MariaDB server
#include <doctest/doctest.h>

#include <InterfaceDefs.h>
#include <TextView.h>

#include <algorithm>
#include <string>

#include "app/editor/SqlEditor.h"
#include "app/grid/ResultGrid.h"
#include "app/support/TabPanel.h"
#include "app/workspace/LogViews.h"
#include "app/workspace/ResultView.h"
#include "app/workspace/SqlTabView.h"
#include "app/workspace/WorkspaceView.h"
#include "tests/app/TestApp.h"

using namespace spyhop;

namespace {

ResultView*
CurrentResult(OpenWorkspace& open)
{
	return dynamic_cast<ResultView*>(open.Tab()->Results()->SelectedContent());
}


// Runs a SELECT and waits until it is known whether its rows can be edited
void
Select(OpenWorkspace& open, const std::string& sql)
{
	open.RunAll(sql);
	REQUIRE(open.WaitUntil([&] { return CurrentResult(open) != nullptr && !CurrentResult(open)->EditInfo().empty(); }));
}


// Runs statements that are no SELECT, which the app asks about
void
Change(OpenWorkspace& open, const std::string& sql)
{
	open.AnswerNext(1);
	open.RunAll(sql);
}


// Sends a key to the text box over the cell, as the keyboard does
void
Press(OpenWorkspace& open, char key)
{
	CurrentResult(open)->Grid()->Editor()->KeyDown(&key, 1);
}


void
Type(OpenWorkspace& open, const std::string& text)
{
	BTextView* editor = CurrentResult(open)->Grid()->Editor();
	editor->Delete();
	editor->Insert(text.c_str());
}


// Applies the edits, and waits until the rows were read again
void
Apply(OpenWorkspace& open)
{
	open.Do([&] { open.Tab()->ApplyEdits(CurrentResult(open)); });
	REQUIRE(open.WaitUntil([&] { return !open.Tab()->IsBusy() && CurrentResult(open)->EditInfo().starts_with("Editing"); }));
}


bool
HasOutput(OpenWorkspace& open, const std::string& action, const std::string& message)
{
	const std::vector<OutputView::Entry>& entries = open.workspace->Output()->Entries();
	return std::any_of(entries.begin(), entries.end(), [&](const OutputView::Entry& entry) {
		return entry.action == action && entry.message.find(message) != std::string::npos;
	});
}


std::string
Rows(ServerFixture& fixture, const std::string& table)
{
	return fixture.Session().Query("SELECT GROUP_CONCAT(CONCAT_WS(':', id, IFNULL(name, 'NULL'), IFNULL(n, 'NULL')) "
		"ORDER BY id SEPARATOR ' ') AS v FROM " + table).Text(0, "v");
}


ServerFixture
MakeTable(const std::string& name)
{
	return ServerFixture({ "CREATE TABLE " + name + " (id INT AUTO_INCREMENT PRIMARY KEY, name VARCHAR(20), n INT, "
		"at DATETIME NULL) ENGINE=InnoDB", "INSERT INTO " + name + " (name, n) VALUES ('one', 1), ('two', 2), ('three', 3)" },
		{ "DROP TABLE " + name });
}

} // namespace


TEST_CASE("Edit: cells are typed into, reviewed, applied and read again")
{
	ServerFixture fixture = MakeTable("spyhop_app_edit");
	OpenWorkspace open("edit");
	Select(open, "SELECT id, name, n, n * 2 AS twice FROM spyhop_app_edit");
	open.Do([&] {
		ResultGrid* grid = CurrentResult(open)->Grid();
		CHECK(CurrentResult(open)->EditInfo() == "Editing " + *Server().profile.defaultSchema + ".spyhop_app_edit");
		CHECK_FALSE(grid->BeginEdit(0, 3));

		// The arrow keys keep the text and go on in the next cell
		REQUIRE(grid->BeginEdit(0, 1));
		CHECK(std::string(grid->Editor()->Text()) == "one");
		Type(open, "ONE");
		Press(open, B_DOWN_ARROW);
		CHECK((grid->Selection().Active() == GridCell{ 1, 1 }));
		CHECK(grid->IsEditing());

		// Escape gives the text up, Enter keeps it and moves down
		Type(open, "never");
		Press(open, B_ESCAPE);
		CHECK_FALSE(grid->IsEditing());
		CHECK(grid->DisplayText(1, 1) == "two");
		REQUIRE(grid->BeginEdit(1, 2, "7"));
		CHECK(std::string(grid->Editor()->Text()) == "7");
		Press(open, B_ENTER);
		CHECK((grid->Selection().Active() == GridCell{ 2, 2 }));

		// Right at the end of the text finds no editable cell on that side, left at the start does
		REQUIRE(grid->BeginEdit(2, 2));
		grid->Editor()->Select(0, 0);
		Press(open, B_LEFT_ARROW);
		CHECK((grid->Selection().Active() == GridCell{ 2, 1 }));
		Press(open, B_ESCAPE);
		CHECK(CurrentResult(open)->PendingCount() == 2);
		grid->ToggleSort(1);
		grid->Selection().SelectCell(1, 1);
	});
	open.Shoot("edit");

	// Cancel changes nothing
	open.Do([&] { open.Tab()->ApplyEdits(CurrentResult(open)); });
	CHECK(Rows(fixture, "spyhop_app_edit") == "1:one:1 2:two:2 3:three:3");
	open.reviewAnswer = 1;
	Apply(open);
	CHECK(Rows(fixture, "spyhop_app_edit") == "1:ONE:1 2:two:7 3:three:3");
	REQUIRE(open.reviews.size() == 2);
	CHECK(open.reviews[1].find("SET `name` = 'ONE' WHERE `id` = 1 LIMIT 1;\n") != std::string::npos);
	open.Do([&] {
		// The new rows are shown in the same tab, order and place
		ResultGrid* grid = CurrentResult(open)->Grid();
		CHECK(open.Tab()->Results()->CountTabs() == 1);
		CHECK(open.Tab()->Results()->LabelAt(0) == "Result 1");
		CHECK(CurrentResult(open)->PendingCount() == 0);
		CHECK(grid->SortedColumn() == 1);
		CHECK((grid->Selection().Active() == GridCell{ 1, 1 }));
		CHECK(grid->DisplayText(2, 3) == "14");
		CHECK(open.workspace->History()->Entries().size() == 3);
	});
	CHECK(open.questions.empty());
}


TEST_CASE("Edit: rows are added and deleted, cells are pasted, cleared and dated")
{
	ServerFixture fixture = MakeTable("spyhop_app_rows");
	OpenWorkspace open("edit rows");
	open.reviewAnswer = 1;
	Select(open, "SELECT * FROM spyhop_app_rows");
	open.Do([&] {
		ResultGrid* grid = CurrentResult(open)->Grid();
		grid->AddRow();
		REQUIRE(grid->Edits().RowCount() == 4);

		// A block goes in from the selected cell, and what does not fit is left out
		grid->Selection().SelectCell(2, 1);
		grid->Selection().ExtendTo(2, 2);
		grid->PasteText("THREE\t33\nfour\t44\nfive\t55\n");
		CHECK(grid->DisplayText(3, 1) == "four");

		// One value fills all selected cells
		grid->Selection().SelectCell(0, 1);
		grid->Selection().ExtendTo(1, 1);
		grid->PasteText("same");
		grid->Selection().SelectCell(0, 2);
		grid->SetSelectedToNull();
		grid->Selection().SelectCell(0, 3);
		grid->EnterCurrentTime();
		CHECK(grid->DisplayText(0, 3).size() == 19);
		grid->Selection().SelectRow(1);
		grid->DeleteSelectedRows();
		CHECK(CurrentResult(open)->PendingCount() == 4);
	});
	open.Shoot("edit-rows");
	Apply(open);
	CHECK(Rows(fixture, "spyhop_app_rows") == "1:same:NULL 3:THREE:33 4:four:44");
	CHECK(fixture.Session().Query("SELECT ABS(TIMESTAMPDIFF(MINUTE, at, UTC_TIMESTAMP())) < 60 AS v FROM spyhop_app_rows "
		"WHERE id = 1").Text(0, "v") == "1");

	// Discard gives everything back
	open.AnswerNext(1);
	open.Do([&] {
		ResultGrid* grid = CurrentResult(open)->Grid();
		grid->AddRow();
		grid->BeginEdit(0, 1, "x");
		BMessage discard('rdis');
		CurrentResult(open)->MessageReceived(&discard);
		CHECK(CurrentResult(open)->PendingCount() == 0);
		CHECK(grid->Edits().RowCount() == 3);
		CHECK(grid->DisplayText(0, 1) == "same");
		REQUIRE(open.questions.size() == 1);
		CHECK(open.questions[0].find("changes of 2 row(s)") != std::string::npos);
	});
}


TEST_CASE("Edit: an error keeps the edits, and a changed script runs as it is written")
{
	ServerFixture fixture = MakeTable("spyhop_app_script");
	OpenWorkspace open("edit script");
	open.reviewAnswer = 1;
	Select(open, "SELECT * FROM spyhop_app_script");

	// The second statement fails, so the first one is undone
	open.Do([&] {
		ResultGrid* grid = CurrentResult(open)->Grid();
		grid->BeginEdit(0, 1, "fine");
		grid->BeginEdit(1, 2, "many");
		open.AnswerNext(0);
		grid->EndEdit();
		open.Tab()->ApplyEdits(CurrentResult(open));
	});
	REQUIRE(open.WaitUntil([&] { return open.questions.size() == 1 && !open.Tab()->IsBusy(); }));
	CHECK(open.questions[0].find("Your changes are still in the grid.") != std::string::npos);
	CHECK(Rows(fixture, "spyhop_app_script") == "1:one:1 2:two:2 3:three:3");
	open.Do([&] {
		CHECK(CurrentResult(open)->PendingCount() == 2);
		CHECK(HasOutput(open, "Apply changes", "None of the changes was saved."));
	});

	// Statements that would end the transaction are refused
	open.AnswerNext(0);
	open.reviewChange = [](const std::string&) { return std::string("DELETE FROM spyhop_app_script WHERE id = 1; COMMIT"); };
	open.Do([&] { open.Tab()->ApplyEdits(CurrentResult(open)); });
	CHECK(open.questions.size() == 2);
	CHECK(Rows(fixture, "spyhop_app_script") == "1:one:1 2:two:2 3:three:3");

	open.reviewChange = [](const std::string&) {
		return std::string("UPDATE spyhop_app_script SET n = 5 WHERE id > 1; DELETE FROM spyhop_app_script WHERE id = 1");
	};
	Apply(open);
	CHECK(Rows(fixture, "spyhop_app_script") == "2:two:5 3:three:5");
}


TEST_CASE("Edit: what cannot be edited says why, and edits are not lost without a question")
{
	ServerFixture fixture = MakeTable("spyhop_app_reasons");
	OpenWorkspace open("edit reasons");
	const auto infoFor = [&](const std::string& sql) {
		Select(open, sql);
		std::string info;
		open.Do([&] { info = CurrentResult(open)->EditInfo(); });
		return info;
	};
	CHECK(infoFor("SELECT COUNT(*) FROM spyhop_app_reasons") == "Read-only: the query uses aggregate functions");
	CHECK(infoFor("SELECT name FROM spyhop_app_reasons") == "Read-only: the result does not include the primary key (id)");
	CHECK(infoFor("SELECT * FROM information_schema.SCHEMATA").find("has no primary key") != std::string::npos);

	// Another script would replace the result
	Select(open, "SELECT * FROM spyhop_app_reasons");
	open.Do([&] {
		open.AnswerNext(0);
		CurrentResult(open)->Grid()->BeginEdit(0, 1, "x");
		open.Tab()->ExecuteAll();
		CHECK_FALSE(open.Tab()->IsBusy());
		CHECK(CurrentResult(open)->PendingCount() == 1);

		// So would closing the result, the tab and the connection
		open.AnswerNext(0);
		open.Tab()->Results()->onCloseRequested(0);
		open.AnswerNext(0);
		open.workspace->CloseTab(0);
		CHECK(open.workspace->Tabs()->CountTabs() == 1);
		CHECK(open.questions.size() == 3);
		CHECK(open.workspace->UnsavedWork() == "\n  • 1 edited row(s) in the results will not be saved");
	});
}


TEST_CASE("Transactions: changes wait for Commit, and Roll back undoes them")
{
	ServerFixture fixture = MakeTable("spyhop_app_commit");
	OpenWorkspace open("commit");
	open.reviewAnswer = 1;
	open.Do([&] {
		CHECK(open.Tab()->Transaction().IsAutoCommit());
		open.Tab()->SetAutoCommit(false);
	});
	REQUIRE(open.WaitUntilIdle());
	Change(open, "UPDATE spyhop_app_commit SET n = 10 WHERE id = 1");
	open.Do([&] { CHECK(open.Tab()->Transaction().PendingCount() == 1); });
	CHECK(Rows(fixture, "spyhop_app_commit") == "1:one:1 2:two:2 3:three:3");

	// Edits of a result join the transaction
	Select(open, "SELECT * FROM spyhop_app_commit");
	open.Do([&] {
		CHECK(CurrentResult(open)->Grid()->DisplayText(0, 2) == "10");
		CurrentResult(open)->Grid()->BeginEdit(1, 2, "20");
		CurrentResult(open)->Grid()->EndEdit();
	});
	Apply(open);
	open.Do([&] { CHECK(open.Tab()->Transaction().PendingCount() == 2); });
	CHECK(Rows(fixture, "spyhop_app_commit") == "1:one:1 2:two:2 3:three:3");
	open.Shoot("transaction");

	// Commit from the window that lists them
	open.reviewAnswer = 2;
	open.Do([&] { open.Tab()->ShowPending(); });
	REQUIRE(open.WaitUntilIdle());
	CHECK(open.reviews.back().find("grid edit  (1 row affected)\nUPDATE ") != std::string::npos);
	CHECK(Rows(fixture, "spyhop_app_commit") == "1:one:10 2:two:20 3:three:3");
	open.Do([&] { CHECK_FALSE(open.Tab()->Transaction().HasPending()); });

	// Roll back asks first
	Change(open, "DELETE FROM spyhop_app_commit WHERE id > 0");
	open.AnswerNext(1);
	open.Do([&] { open.Tab()->Rollback(); });
	REQUIRE(open.WaitUntilIdle());
	CHECK(Rows(fixture, "spyhop_app_commit") == "1:one:10 2:two:20 3:three:3");
	open.Do([&] { CHECK(HasOutput(open, "ROLLBACK", "1 statement(s) undone.")); });
}


TEST_CASE("Transactions: typed statements, implicit commits and turning auto-commit on again")
{
	ServerFixture fixture = MakeTable("spyhop_app_typed");
	OpenWorkspace open("typed");
	Change(open, "SET autocommit = 0; INSERT INTO spyhop_app_typed (name) VALUES ('four')");
	open.Do([&] {
		CHECK_FALSE(open.Tab()->Transaction().IsAutoCommit());
		CHECK(open.Tab()->Transaction().PendingCount() == 1);
	});

	// A statement that commits by itself
	Change(open, "ALTER TABLE spyhop_app_typed COMMENT = 'changed'");
	open.Do([&] {
		CHECK_FALSE(open.Tab()->Transaction().HasPending());
		CHECK(HasOutput(open, "Transaction", "always commits"));
	});
	CHECK(Rows(fixture, "spyhop_app_typed").ends_with("4:four:NULL"));

	// Turning auto-commit on asks what to do
	Change(open, "DELETE FROM spyhop_app_typed WHERE id = 4");
	open.AnswerNext(0);
	open.Do([&] {
		open.Tab()->SetAutoCommit(true);
		CHECK_FALSE(open.Tab()->Transaction().IsAutoCommit());
	});
	open.AnswerNext(1);
	open.Do([&] { open.Tab()->SetAutoCommit(true); });
	REQUIRE(open.WaitUntilIdle());
	open.Do([&] { CHECK(open.Tab()->Transaction().IsAutoCommit()); });
	CHECK(Rows(fixture, "spyhop_app_typed").ends_with("4:four:NULL"));

	// START TRANSACTION in auto-commit mode
	Change(open, "START TRANSACTION; DELETE FROM spyhop_app_typed WHERE id = 4");
	open.Do([&] {
		CHECK(open.Tab()->Transaction().IsExplicit());
		open.Tab()->Commit();
	});
	REQUIRE(open.WaitUntilIdle());
	open.Do([&] { CHECK_FALSE(open.Tab()->Transaction().IsActive()); });
	CHECK(Rows(fixture, "spyhop_app_typed") == "1:one:1 2:two:2 3:three:3");
}


TEST_CASE("Transactions: a lost connection never runs the rest of a transaction")
{
	ServerFixture fixture = MakeTable("spyhop_app_lost");
	OpenWorkspace open("lost");
	open.Do([&] { open.Tab()->SetAutoCommit(false); });
	Change(open, "UPDATE spyhop_app_lost SET n = 0 WHERE id = 1");
	open.RunAll("SELECT CONNECTION_ID()");
	std::string id;
	open.Do([&] { id = CurrentResult(open)->Grid()->Edits().Cell(0, 0).value_or(""); });
	fixture.Session().Query("KILL " + id);

	// The server has undone the first change, so the second one must not run alone
	Change(open, "UPDATE spyhop_app_lost SET n = 0 WHERE id = 2");
	open.Do([&] {
		CHECK(HasOutput(open, "Connect", "Nothing was run now."));
		CHECK(HasOutput(open, "Transaction", "The connection was lost"));
		CHECK_FALSE(open.Tab()->Transaction().HasPending());
		CHECK_FALSE(open.Tab()->Transaction().IsAutoCommit());
	});
	CHECK(Rows(fixture, "spyhop_app_lost") == "1:one:1 2:two:2 3:three:3");

	// The next script gets a new session in the same mode
	Change(open, "UPDATE spyhop_app_lost SET n = 0 WHERE id = 3");
	open.Do([&] { CHECK(open.Tab()->Transaction().PendingCount() == 1); });
	CHECK(Rows(fixture, "spyhop_app_lost") == "1:one:1 2:two:2 3:three:3");
}


TEST_CASE("Tabs: closing one with uncommitted changes can commit them, and one that is running can be closed")
{
	ServerFixture fixture = MakeTable("spyhop_app_close");
	OpenWorkspace open("close");
	open.Do([&] {
		open.workspace->AddTab();
		open.Tab()->SetAutoCommit(false);
	});
	Change(open, "UPDATE spyhop_app_close SET n = 9 WHERE id = 1");

	// Commit, and then the text is not worth saving
	open.AnswerNext(2);
	open.AnswerNext(1);
	open.Do([&] { open.workspace->CloseTab(1); });
	REQUIRE(open.WaitUntil([&] { return open.workspace->Tabs()->CountTabs() == 1; }));
	CHECK(Rows(fixture, "spyhop_app_close") == "1:one:9 2:two:2 3:three:3");

	// The answers of a script that was running come too late for its tab, and must do no harm
	open.AnswerNext(1);
	open.Do([&] {
		open.workspace->AddTab("SELECT SLEEP(1)");
		open.Tab()->ExecuteAll();
	});
	REQUIRE(open.WaitUntil([&] { return open.Tab()->Status().starts_with("Waiting"); }));
	open.Do([&] { open.workspace->CloseTab(1); });
	snooze(1500000);
	open.RunAll("SELECT 1");
	open.Do([&] { CHECK(open.workspace->Tabs()->CountTabs() == 1); });
}
