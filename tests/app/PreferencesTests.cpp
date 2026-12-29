// Tests of the Preferences window, and of what the preferences do in the other windows
#include <doctest/doctest.h>

#include <Button.h>
#include <CheckBox.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <TextControl.h>

#include <cstdlib>
#include <string>

#include "app/AppServices.h"
#include "app/MainWindow.h"
#include "app/admin/ProcessesPage.h"
#include "app/admin/StatusPage.h"
#include "app/editor/SqlEditor.h"
#include "app/grid/ResultGrid.h"
#include "app/support/TabPanel.h"
#include "app/workspace/ResultView.h"
#include "app/workspace/SqlTabView.h"
#include "app/workspace/WorkspaceView.h"
#include "tests/app/TestApp.h"
#include "tests/app/WindowPicture.h"

using namespace spyhop;

namespace {

// The settings are shared by all tests, so each one leaves the defaults behind
struct DefaultSettings {
	DefaultSettings() { Restore(); }
	~DefaultSettings() { Restore(); }

	static void Restore()
	{
		AppServices& services = AppServices::Get();
		services.settings = AppSettings();
		services.settingsStore.Save(services.settings);
	}
};


// Chooses the command in the File menu and gives the window that opens
BWindow*
OpenPreferences(OpenWorkspace& open)
{
	open.Do([&] {
		BMenuItem* item = open.window->KeyMenuBar()->FindItem("Preferences…");
		REQUIRE(item != nullptr);
		CHECK(item->IsEnabled());
		open.window->PostMessage(item->Message());
	});
	BWindow* dialog = FindWindow("Preferences");
	REQUIRE(dialog != nullptr);
	return dialog;
}


// Fills in the window and presses a button
void
Fill(BWindow* dialog, const char* rowLimit, const char* fontSize, const char* refresh, bool isManualCommit, const char* button)
{
	REQUIRE(dialog->LockWithTimeout(5000000) == B_OK);
	dynamic_cast<BTextControl*>(dialog->FindView("row limit"))->SetText(rowLimit);
	dynamic_cast<BTextControl*>(dialog->FindView("font size"))->SetText(fontSize);
	dynamic_cast<BTextControl*>(dialog->FindView("refresh"))->SetText(refresh);
	dynamic_cast<BCheckBox*>(dialog->FindView("manual commit"))->SetValue(isManualCommit ? B_CONTROL_ON : B_CONTROL_OFF);
	dynamic_cast<BButton*>(dialog->FindView(button))->Invoke();
	dialog->Unlock();
}


std::string
RowLimitLabel(const SqlTabView* tab)
{
	return dynamic_cast<BMenuField*>(tab->FindView("row limit field"))->MenuItem()->Label();
}


double
FontSize(const SqlTabView* tab)
{
	return tab->Editor()->SendMessage(SCI_STYLEGETSIZEFRACTIONAL, STYLE_DEFAULT) / double(SC_FONT_SIZE_MULTIPLIER);
}


// The rate that is marked in the menu of an administration page
std::string
MarkedRate(const AdminPage* page)
{
	const BMenuItem* item = dynamic_cast<BMenuField*>(page->FindView("rate"))->Menu()->FindMarked();
	return item != nullptr ? item->Label() : "";
}

} // namespace


TEST_CASE("Preferences: Cancel changes nothing, a wrong value is explained, and OK saves")
{
	const DefaultSettings defaults;
	AppServices& services = AppServices::Get();
	OpenWorkspace open("preferences");

	// The values in use are shown
	BWindow* dialog = OpenPreferences(open);
	REQUIRE(dialog->LockWithTimeout(5000000) == B_OK);
	CHECK(std::string(dynamic_cast<BTextControl*>(dialog->FindView("row limit"))->Text()) == "1000");
	CHECK(std::string(dynamic_cast<BTextControl*>(dialog->FindView("font size"))->Text()) == "13");
	CHECK(std::string(dynamic_cast<BTextControl*>(dialog->FindView("refresh"))->Text()) == "2");
	CHECK(dynamic_cast<BCheckBox*>(dialog->FindView("manual commit"))->Value() == B_CONTROL_OFF);
	dialog->Unlock();
	Fill(dialog, "5", "20", "7", true, "cancel");

	// The main window can be locked again once the dialog is gone
	open.Do([&] {
		CHECK(services.settings.rowLimit == 1000);
		CHECK_FALSE(services.settings.startTabsInManualCommit);
	});
	CHECK(services.settingsStore.Load().rowLimit == 1000);

	// A wrong value: the window stays open, with the caret in that field
	dialog = OpenPreferences(open);
	open.AnswerNext(0);
	Fill(dialog, "250", "7", "7", true, "ok");
	CHECK(WaitUntil(dialog, [&] {
		return open.questions.size() == 1 && dynamic_cast<BTextControl*>(dialog->FindView("font size"))->TextView()->IsFocus();
	}));
	REQUIRE(open.questions.size() == 1);
	CHECK(open.questions[0] == "Preferences: The editor font size must be between 8 and 40.");
	CHECK(services.settingsStore.Load().rowLimit == 1000);

	// The corrected values are used and are in the file
	Fill(dialog, "250", "20", "7", true, "ok");
	open.Do([&] { CHECK(services.settings.rowLimit == 250); });
	const AppSettings saved = services.settingsStore.Load();
	CHECK(saved.rowLimit == 250);
	CHECK(saved.editorFontSize == 20);
	CHECK(saved.refreshSeconds == 7);
	CHECK(saved.startTabsInManualCommit);

	// A picture of the window, which loses its layout by that
	if (const char* folder = std::getenv("SPYHOP_TEST_SHOTS")) {
		dialog = OpenPreferences(open);
		REQUIRE(dialog->LockWithTimeout(5000000) == B_OK);
		CHECK(SaveDialogPicture(dialog, std::string(folder) + "/preferences.png"));
		dialog->PostMessage(B_QUIT_REQUESTED);
		dialog->Unlock();
		open.Do([] {});
	}
}

TEST_CASE("Preferences: new tabs and pages use them, and open ones keep their own choices")
{
	const DefaultSettings defaults;
	OpenWorkspace open("preferences use");
	SqlTabView* oldTab = nullptr;
	AdminPage* oldPage = nullptr;
	open.Do([&] {
		oldTab = open.Tab();
		CHECK(RowLimitLabel(oldTab) == "1,000");
		CHECK(FontSize(oldTab) == 13);
		oldPage = open.workspace->OpenAdminPage(AdminPageKind::Status);
		CHECK(MarkedRate(oldPage) == "2 s");
	});
	Fill(OpenPreferences(open), "3", "20", "7", true, "ok");

	// The row limit is one setting for all tabs; the font, the commit mode and the rate are only for what is opened now
	CHECK(open.WaitUntil([&] { return RowLimitLabel(oldTab) == "3"; }));
	open.Do([&] {
		CHECK(FontSize(oldTab) == 13);
		CHECK(oldTab->Transaction().IsAutoCommit());
		CHECK(MarkedRate(oldPage) == "2 s");
		CHECK(MarkedRate(open.workspace->OpenAdminPage(AdminPageKind::Processes)) == "7 s");

		open.workspace->AddTab();
		CHECK(RowLimitLabel(open.Tab()) == "3");
		CHECK(FontSize(open.Tab()) == 20);
		CHECK_FALSE(open.Tab()->Transaction().IsAutoCommit());
		CHECK(dynamic_cast<BCheckBox*>(open.Tab()->FindView("auto-commit"))->Value() == B_CONTROL_OFF);
	});

	// The session really has the mode, and no more rows are read than the limit
	open.RunAll("SELECT @@autocommit AS mode; SELECT 1 AS n UNION ALL SELECT 2 UNION ALL SELECT 3 UNION ALL SELECT 4 UNION ALL SELECT 5");
	open.Do([&] {
		REQUIRE(open.Tab()->Results()->CountTabs() == 2);
		const auto resultAt = [&](int index) { return dynamic_cast<ResultView*>(open.Tab()->Results()->ContentAt(index)); };
		CHECK(resultAt(0)->Grid()->DisplayText(0, 0) == "0");
		CHECK(resultAt(1)->Grid()->DataRows().size() == 3);
	});
	open.Shoot("preferences-new-tab");

	// The tab can still switch its mode, and the next one starts in the preferred one again
	open.Do([&] { open.Tab()->SetAutoCommit(true); });
	CHECK(open.WaitUntilIdle());
	open.Do([&] {
		CHECK(open.Tab()->Transaction().IsAutoCommit());
		open.workspace->AddTab();
		CHECK_FALSE(open.Tab()->Transaction().IsAutoCommit());
	});
}

TEST_CASE("Preferences: a row limit chosen in a tab is the preference")
{
	const DefaultSettings defaults;
	OpenWorkspace open("preferences row limit");
	SqlTabView* first = nullptr;
	open.Do([&] {
		AppServices::Get().settings.rowLimit = 250;
		first = open.Tab();
		open.workspace->AddTab();

		// The menu also offers the limit that is not one of its own
		open.window->MenusBeginning();
		BMenu* menu = dynamic_cast<BMenuField*>(open.Tab()->FindView("row limit field"))->Menu();
		REQUIRE(menu->FindMarked() != nullptr);
		CHECK(std::string(menu->FindMarked()->Label()) == "250");
		BMenuItem* item = menu->FindItem("10,000");
		REQUIRE(item != nullptr);
		item->Messenger().SendMessage(item->Message());
	});

	// Both tabs show it, and so does the window
	CHECK(open.WaitUntil([&] { return RowLimitLabel(open.Tab()) == "10,000" && RowLimitLabel(first) == "10,000"; }));
	CHECK(AppServices::Get().settingsStore.Load().rowLimit == 10000);
	BWindow* dialog = OpenPreferences(open);
	REQUIRE(dialog->LockWithTimeout(5000000) == B_OK);
	CHECK(std::string(dynamic_cast<BTextControl*>(dialog->FindView("row limit"))->Text()) == "10000");
	dynamic_cast<BButton*>(dialog->FindView("cancel"))->Invoke();
	dialog->Unlock();
	open.Do([] {});
}
