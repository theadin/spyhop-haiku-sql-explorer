// Tests of the table designer in the real windows
#include <doctest/doctest.h>

#include <TextControl.h>

#include <string>
#include <vector>

#include "app/designer/TableDesignerView.h"
#include "app/editor/SqlEditor.h"
#include "app/grid/CellEditor.h"
#include "app/grid/EditTable.h"
#include "app/connection/ServerConnection.h"
#include "app/support/LoadingPanel.h"
#include "app/support/TabPanel.h"
#include "app/workspace/LogViews.h"
#include "app/workspace/SqlTabView.h"
#include "app/workspace/WorkspaceView.h"
#include "core/designer/TableReader.h"
#include "tests/app/TestApp.h"

using namespace spyhop;

namespace {

// Types into a cell and leaves it
void
Type(EditTable* table, int row, int column, const std::string& text)
{
	REQUIRE(table->BeginEdit(row, column));
	table->Editor()->SetText(text.c_str());
	table->EndEdit();
}


// Opens the designer and waits for the server
TableDesignerView*
OpenDesigner(OpenWorkspace& open, const std::optional<std::string>& table)
{
	TableDesignerView* designer = nullptr;
	open.Do([&] { designer = open.workspace->OpenDesigner(Server().profile.defaultSchema.value(), table); });
	CHECK(open.WaitUntil([&] { return !designer->IsBusy(); }));
	return designer;
}


std::string
ColumnNames(const TableDesignerView* designer)
{
	std::string names;
	for (const ColumnDefinition& column : designer->Design().table.columns)
		names += (names.empty() ? "" : " ") + column.name;
	return names;
}

} // namespace


TEST_CASE("Designer: the pages are covered while the table is read")
{
	OpenWorkspace open("designer loading");
	TableDesignerView* designer = nullptr;
	open.Do([&] {
		open.workspace->Connection().Post([](ServerConnection&) { snooze(1500000); });
		designer = open.workspace->OpenDesigner(Server().profile.defaultSchema.value(), std::nullopt);
	});
	CHECK(open.WaitUntil([&] { return designer->Loading()->IsCovered(); }, 1));
	open.Do([&] { CHECK(designer->IsBusy()); });
	CHECK(open.WaitUntil([&] { return !designer->IsBusy(); }));
	open.Do([&] { CHECK_FALSE(designer->Loading()->IsCovered()); });
}


TEST_CASE("Designer: a new table is made, then changed")
{
	ServerFixture fixture({}, { "DROP TABLE IF EXISTS spyhop_app_design", "DROP TABLE IF EXISTS spyhop_app_designed" });
	OpenWorkspace open("designer");
	TableDesignerView* designer = OpenDesigner(open, std::nullopt);
	open.Do([&] {
		CHECK(designer->Title() == "New table");
		CHECK_FALSE(designer->HasChanges());

		// Without a name there is nothing to run
		designer->AddColumn();
	});
	open.AnswerNext(0);
	open.Do([&] { designer->Apply(); });
	CHECK(open.questions.size() == 1);
	CHECK(open.reviews.empty());

	open.Do([&] {
		dynamic_cast<BTextControl*>(designer->FindView("table name"))->SetText("spyhop_app_design");
		EditTable* columns = designer->Columns();
		Type(columns, 0, 0, "id");
		columns->Toggle(0, 2);
		columns->Toggle(0, 4);
		columns->Toggle(0, 5);

		// Tab goes to the next cell with text, and the new column is behind the first one
		designer->AddColumn();
		CHECK(columns->IsEditing());
		CHECK(columns->Row() == 1);
		columns->Editor()->SetText("email");
		columns->Editor()->KeyDown("\t", 1);
		CHECK(columns->CurrentColumn() == 1);
		CHECK(columns->IsEditing());
		columns->Editor()->SetText("varchar(100)");

		// The button takes over what is still in the text box
		designer->AddIndex();
		CHECK_FALSE(columns->IsEditing());
		CHECK(designer->Design().table.columns[0].dataType == "int unsigned");
		CHECK(designer->Design().table.columns[0].isNotNull);
		CHECK(designer->Design().table.columns[1].dataType == "varchar(100)");
		CHECK(designer->Design().table.indexes[0].name == "idx_email");
		designer->Indexes()->Choose(0, 2, 0);
		designer->Indexes()->Choose(0, 1, 1);
		CHECK(designer->Indexes()->textOf(0, 2) == "email, id");
		designer->AddTrigger("BEFORE", "UPDATE");
		designer->TriggerEditor()->SetSql("CREATE TRIGGER t BEFORE UPDATE ON x FOR EACH ROW BEGIN SET @a = 1; SET @b = 2; END");
	});
	open.Shoot("designer-new");

	// Cancel changes nothing
	open.Do([&] { designer->Apply(); });
	REQUIRE(open.reviews.size() == 1);
	CHECK(open.reviews[0].find("DELIMITER $$") != std::string::npos);
	CHECK(designer->TableName() == std::nullopt);

	open.reviewAnswer = 1;
	open.Do([&] { designer->Apply(); });
	CHECK(open.WaitUntil([&] { return !designer->IsBusy(); }));
	open.Do([&] {
		CHECK(designer->Title() == "spyhop_app_design (design)");
		CHECK(open.workspace->Tabs()->LabelAt(open.workspace->Tabs()->IndexOf(designer)) == "spyhop_app_design (design)");
		CHECK_FALSE(designer->HasChanges());
		CHECK(designer->Design().table.triggers.size() == 1);
		CHECK(open.workspace->Output()->Entries().size() == 2);

		// The same table opens no second tab
		CHECK(open.workspace->OpenDesigner(designer->Schema(), "spyhop_app_design") == designer);
	});

	// Change it under another name
	open.Do([&] {
		dynamic_cast<BTextControl*>(designer->FindView("table name"))->SetText("spyhop_app_designed");
		designer->Columns()->Select(1, 0);
		designer->MoveColumn(-1);
		CHECK(ColumnNames(designer) == "email id");
		Type(designer->Columns(), 0, 0, "mail");
		CHECK(designer->Indexes()->textOf(0, 2) == "mail, id");
		designer->Apply();
	});
	CHECK(open.WaitUntil([&] { return !designer->IsBusy(); }));
	open.Do([&] {
		CHECK(designer->Title() == "spyhop_app_designed (design)");
		CHECK(ColumnNames(designer) == "mail id");
		CHECK_FALSE(designer->HasChanges());
	});
	CHECK(open.questions.size() == 1);
	open.Do([&] { designer->Pages()->Select(3); designer->SelectTrigger(0); });
	open.Shoot("designer-trigger");
}

TEST_CASE("Designer: errors keep the edits, and closing asks")
{
	ServerFixture fixture({ "CREATE TABLE spyhop_app_errors (a INT PRIMARY KEY, b VARCHAR(20) DEFAULT 'x', KEY ix_b (b)) "
		"ENGINE=InnoDB COMMENT='first'", "INSERT INTO spyhop_app_errors VALUES (1, 'x')" },
		{ "DROP TABLE spyhop_app_errors" });
	OpenWorkspace open("designer errors");
	TableDesignerView* designer = OpenDesigner(open, "spyhop_app_errors");
	open.Shoot("designer-columns");
	open.reviewAnswer = 1;

	// A column that an index uses, and an index text that means nothing
	open.AnswerNext(0);
	open.AnswerNext(0);
	open.Do([&] {
		designer->Columns()->Select(1, 0);
		designer->DeleteColumn();
		CHECK(ColumnNames(designer) == "a b");
		REQUIRE(designer->Indexes()->BeginEdit(0, 2));
		designer->Indexes()->Editor()->SetText("a b c");
		designer->Apply();
		CHECK(designer->Indexes()->textOf(0, 2) == "b");
	});
	CHECK(open.questions.size() == 2);
	CHECK(open.reviews.empty());

	// The first statement works and the second does not
	open.AnswerNext(0);
	open.reviewChange = [](const std::string& sql) { return sql + "\nALTER TABLE spyhop_app_errors DROP COLUMN missing;"; };
	open.Do([&] {
		Type(designer->Columns(), 1, 11, "changed");
		designer->Apply();
	});
	CHECK(open.WaitUntil([&] { return open.questions.size() == 3; }));
	open.Do([&] {
		CHECK(open.questions[2].find("1 of 2 statements") != std::string::npos);
		CHECK(designer->HasChanges());
		CHECK(open.workspace->UnsavedWork().find("\"spyhop_app_errors (design)\"") != std::string::npos);
		CHECK(open.workspace->Output()->Entries().back().isError);
	});

	// Revert shows what is on the server now
	open.AnswerNext(1);
	open.Do([&] { designer->Revert(); });
	CHECK(open.WaitUntil([&] { return !designer->IsBusy(); }));
	open.Do([&] {
		CHECK_FALSE(designer->HasChanges());
		CHECK(designer->Design().table.columns[1].comment == "changed");
		CHECK(open.workspace->UnsavedWork().empty());
	});

	// Closing asks when there is something to lose, and the SQL tabs are still the ones that are saved
	const int index = 1;
	open.AnswerNext(0);
	open.Do([&] {
		designer->Columns()->Toggle(1, 3);
		REQUIRE(open.workspace->Tabs()->IndexOf(designer) == index);
		open.workspace->CloseTab(index);
		CHECK(open.workspace->Tabs()->CountTabs() == 2);
	});
	open.AnswerNext(1);
	open.Do([&] {
		open.workspace->CloseTab(index);
		CHECK(open.workspace->Tabs()->CountTabs() == 1);
		CHECK(open.workspace->CurrentTab() != nullptr);
	});
	CHECK(open.questions.size() == 6);
}
