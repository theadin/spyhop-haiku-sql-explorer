// Tests of the administration pages in the real windows
#include <doctest/doctest.h>

#include <Button.h>
#include <CheckBox.h>
#include <TextControl.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <thread>

#include "app/admin/ChartView.h"
#include "app/admin/ProcessesPage.h"
#include "app/admin/RecordList.h"
#include "app/admin/StatusPage.h"
#include "app/admin/UsersPage.h"
#include "app/admin/VariablesPage.h"
#include "app/editor/SqlEditor.h"
#include "app/grid/EditTable.h"
#include "app/connection/ServerConnection.h"
#include "app/support/LoadingPanel.h"
#include "app/support/TabPanel.h"
#include "app/support/TextPrompt.h"
#include "app/workspace/WorkspaceView.h"
#include "tests/app/TestApp.h"
#include "tests/app/WindowPicture.h"

using namespace spyhop;

namespace {

// Opens a page and waits for its content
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


// Fills in the account dialog and presses its button
void
FillAccount(const char* title, const std::string& name, const std::string& password, const std::string& repeated,
	const std::string& picture = "")
{
	BWindow* window = FindWindow(title);
	REQUIRE(window != nullptr);
	REQUIRE(window->LockWithTimeout(5000000) == B_OK);
	const auto type = [&](const char* field, const std::string& text) {
		dynamic_cast<BTextControl*>(window->FindView(field))->SetText(text.c_str());
	};
	if (!name.empty())
		type("user name", name);
	type("password", password);
	type("repeated", repeated);
	const char* folder = std::getenv("SPYHOP_TEST_SHOTS");
	if (folder != nullptr && !picture.empty())
		CHECK(SaveDialogPicture(window, std::string(folder) + "/" + picture + ".png"));
	dynamic_cast<BButton*>(window->FindView("accept"))->Invoke();
	window->Unlock();
}


bool
CanLogIn(const std::string& userName, const std::string& password)
{
	ConnectionProfile profile = Server().profile;
	profile.userName = userName;
	profile.defaultSchema.reset();
	try {
		DbSession session(profile, password);
		return true;
	} catch (const DbError&) {
		return false;
	}
}


// The row of a privilege in the table
int
RowOf(const UsersPage* page, const std::string& privilege)
{
	for (int row = 0; row < page->Privileges()->RowCount(); row++) {
		if (page->Privileges()->textOf(row, 1) == privilege)
			return row;
	}
	return -1;
}


// True when a part of the page has a place in the window where the user can see it
bool
IsVisible(BView* page, BView* part)
{
	const BRect frame = part->ConvertToScreen(part->Bounds());
	return !part->IsHidden() && frame.Height() > 60 && frame.Width() > 60
		&& page->ConvertToScreen(page->Bounds()).Contains(frame);
}

} // namespace


TEST_CASE("Administration: a page is covered while its first content loads")
{
	OpenWorkspace open("loading", AdminServer());
	AdminPage* page = nullptr;
	open.Do([&] {
		// Something slow that the page has to wait for
		open.workspace->Connection().Post([](ServerConnection&) { snooze(1500000); });
		page = open.workspace->OpenAdminPage(AdminPageKind::Variables);
	});
	CHECK(open.WaitUntil([&] { return page->Loading()->IsCovered(); }, 1));
	open.Do([&] {
		CHECK(page->IsBusy());
		CHECK(page->Loading()->Text() == "Loading variables…");
	});
	CHECK(open.WaitUntil([&] { return !page->IsBusy(); }));
	open.Do([&] { CHECK_FALSE(page->Loading()->IsCovered()); });

	// Reading it again leaves the page as it is
	open.Do([&] {
		open.workspace->Connection().Post([](ServerConnection&) { snooze(600000); });
		page->Reload();
	});
	bool wasCovered = false;
	CHECK(open.WaitUntil([&] {
		wasCovered = wasCovered || page->Loading()->IsCovered();
		return !page->IsBusy();
	}));
	CHECK_FALSE(wasCovered);
}


TEST_CASE("Administration: the server status is read again and again")
{
	OpenWorkspace open("status", AdminServer());
	StatusPage* page = OpenPage<StatusPage>(open, AdminPageKind::Status);
	open.Do([&] {
		CHECK(page->Error().empty());
		CHECK(page->QueriesChart()->ValueText() == "—");
		CHECK(IsVisible(page, page->Counters()));
		CHECK(IsVisible(page, page->QueriesChart()));
		CHECK(page->Counters()->Records().size() > 200);
		CHECK(page->Counters()->Records().at("Uptime")[1] == std::to_string(page->History().Number("Uptime")));

		// The selection stays when the counters are read again
		page->SetFilter("questions");
		CHECK(page->Counters()->Records().contains("Questions"));
		CHECK_FALSE(page->Counters()->Records().contains("Uptime"));
		page->Counters()->Select("Questions");
	});
	CHECK(open.WaitUntil([&] { return page->History().QueriesPerSecond().Samples().size() >= 4; }));
	open.Do([&] {
		CHECK(page->QueriesChart()->ValueText() != "—");
		CHECK(page->Counters()->SelectedKey() == "Questions");
		page->SetFilter("");
		CHECK(page->Counters()->SelectedKey() == "Questions");

		// The same page opens once
		CHECK(open.workspace->OpenAdminPage(AdminPageKind::Status) == page);

		// The mouse shows an older point
		page->QueriesChart()->MouseMoved(BPoint(page->QueriesChart()->Bounds().right - 14, 80), B_ENTERED_VIEW, nullptr);
	});
	open.Shoot("admin-status");
}


TEST_CASE("Administration: a connection is found and closed")
{
	OpenWorkspace open("processes", AdminServer());
	DbSession other(Server().profile, Server().password);
	const std::string id = other.Query("SELECT CONNECTION_ID() AS id").Text(0, "id");
	ProcessesPage* page = OpenPage<ProcessesPage>(open, AdminPageKind::Processes);
	open.Do([&] {
		CHECK(IsVisible(page, page->List()));
		REQUIRE(page->List()->Records().contains(id));
		CHECK(page->List()->Records().at(id)[1] == Server().profile.userName);
		CHECK(page->Summary().find(" active") != std::string::npos);

		// Without a selection nothing happens; a hidden connection is not selected any more
		page->KillSelected(true);
		page->List()->Select(id);
		page->SetHideSleeping(true);
		CHECK_FALSE(page->List()->Records().contains(id));
		CHECK_FALSE(page->List()->SelectedKey());
		page->KillSelected(true);
		CHECK(open.reviews.empty());
		page->SetHideSleeping(false);
		page->List()->Select(id);
	});
	open.Shoot("admin-connections");

	// Cancel, then do it
	open.Do([&] { page->KillSelected(true); });
	REQUIRE(open.reviews.size() == 1);
	CHECK(open.reviews[0] == "KILL " + id + ";");
	CHECK(other.Ping());
	open.reviewAnswer = 1;
	open.Do([&] { page->KillSelected(true); });
	CHECK(open.WaitUntil([&] { return !page->List()->Records().contains(id); }));
	CHECK_FALSE(other.Ping());
	open.Do([&] {
		REQUIRE(open.workspace->Output()->Entries().size() == 1);
		CHECK(open.workspace->Output()->Entries()[0].message == "Done.");
	});
}


TEST_CASE("Administration: a global variable is changed")
{
	OpenWorkspace open("variables", AdminServer());
	VariablesPage* page = OpenPage<VariablesPage>(open, AdminPageKind::Variables);
	const auto valueOf = [&](const char* name) { return page->List()->Records().at(name)[1]; };
	std::string before;
	open.Do([&] {
		CHECK(IsVisible(page, page->List()));
		before = valueOf("max_connect_errors");
		CHECK(page->List()->Records().size() > 300);
		page->SetFilter("max_connect");
		CHECK(page->List()->Records().size() < 10);
		page->List()->Select("max_connect_errors");
	});
	open.Shoot("admin-variables");

	open.reviewAnswer = 1;
	for (const std::string& value : { std::string("4321"), before }) {
		TextPrompt::SetResponder([&](const std::string&) { return value; });
		open.Do([&] { page->EditSelected(); });
		CHECK(open.WaitUntil([&] { return !page->IsBusy() && valueOf("max_connect_errors") == value; }));
		CHECK(open.reviews.back() == "SET GLOBAL max_connect_errors = " + value + ";");
	}

	// The server refuses a text
	TextPrompt::SetResponder([](const std::string&) { return "many"; });
	open.AnswerNext(0);
	open.Do([&] { page->EditSelected(); });
	CHECK(open.WaitUntil([&] { return open.questions.size() == 1 && !page->IsBusy(); }));

	// Values of the session are only shown
	open.Do([&] {
		page->ShowGlobal(false);
		page->EditSelected();
	});
	CHECK(open.WaitUntil([&] { return !page->IsBusy(); }));
	CHECK(open.reviews.size() == 3);
	TextPrompt::SetResponder(nullptr);
}


TEST_CASE("Administration: an account is made, gets privileges and is dropped")
{
	const std::string name = "spyhop_app_user";
	const auto dropAccount = [&] {
		DbSession(AdminServer().profile, AdminServer().password).Query("DROP USER IF EXISTS '" + name + "'@'%'");
	};
	dropAccount();
	OpenWorkspace open("users", AdminServer());
	UsersPage* page = OpenPage<UsersPage>(open, AdminPageKind::Users);
	const auto waitForPage = [&] { CHECK(open.WaitUntil([&] { return !page->IsBusy(); })); };
	open.Do([&] {
		CHECK(page->Error().empty());
		CHECK(page->Accounts().size() >= 4);
		CHECK(IsVisible(page, page->Privileges()));
		CHECK(page->Privileges()->RowCount() > 25);
	});

	// The passwords have to be the same
	open.reviewAnswer = 1;
	open.AnswerNext(0);
	std::thread adding([&] { open.Do([&] { page->AddAccount(); }); });
	FillAccount("New Account", name, "one", "two");
	CHECK(WaitUntil(FindWindow("New Account"), [&] { return open.questions.size() == 1; }));
	FillAccount("New Account", name, "s3cret'x", "s3cret'x", "admin-new-account");
	adding.join();
	CHECK(open.WaitUntil([&] { return !page->IsBusy() && page->Selected() != nullptr && page->Selected()->userName == name; }));
	CHECK(open.reviews.back() == "CREATE USER '" + name + "'@'%' IDENTIFIED BY '********';");
	CHECK(CanLogIn(name, "s3cret'x"));

	// Privileges for the test schema
	const std::string scope = GrantScope::PatternFor(*Server().profile.defaultSchema);
	open.Do([&] {
		CHECK(page->SelectScope(scope));
		CHECK_FALSE(page->HasUnappliedChanges());
		EditTable* table = page->Privileges();
		CHECK(RowOf(page, "FILE") == -1);
		table->Toggle(RowOf(page, "SELECT"), 0);
		table->Toggle(RowOf(page, "INSERT"), 0);
		CHECK(page->HasUnappliedChanges());
		CHECK(open.workspace->UnsavedWork().find("Users and privileges") != std::string::npos);
		table->Select(RowOf(page, "INSERT"), 0);
	});
	open.Shoot("admin-privileges");

	// Leaving asks first
	open.AnswerNext(0);
	open.Do([&] {
		CHECK_FALSE(page->SelectAccount(0));
		CHECK(page->Selected()->userName == name);
		CHECK(page->HasUnappliedChanges());
		page->ApplyPrivileges();
	});
	waitForPage();
	open.Do([&] {
		CHECK(open.reviews.back() == "GRANT INSERT, SELECT ON `" + scope + "`.* TO '" + name + "'@'%';");
		CHECK_FALSE(page->HasUnappliedChanges());
		CHECK(page->Privileges()->isChecked(RowOf(page, "SELECT"), 0));
		CHECK_FALSE(page->Privileges()->isChecked(RowOf(page, "UPDATE"), 0));
		CHECK(page->GrantsText()->Text().find(scope) != std::string::npos);

		// Take one away, and allow passing the rest on
		page->Privileges()->Toggle(RowOf(page, "INSERT"), 0);
		page->GrantOption()->SetValue(B_CONTROL_ON);
		page->GrantOption()->Invoke();
	});
	CHECK(open.WaitUntil([&] { return page->HasUnappliedChanges(); }));
	snooze(100000);
	open.Do([&] { page->ApplyPrivileges(); });
	waitForPage();
	open.Do([&] {
		CHECK(open.reviews.back() == "REVOKE INSERT ON `" + scope + "`.* FROM '" + name + "'@'%';\nGRANT USAGE ON `" + scope
			+ "`.* TO '" + name + "'@'%' WITH GRANT OPTION;");
		CHECK(page->GrantOption()->Value() == B_CONTROL_ON);
		CHECK_FALSE(page->Privileges()->isChecked(RowOf(page, "INSERT"), 0));
		page->Privileges()->Toggle(RowOf(page, "UPDATE"), 0);
		page->Revert();
		CHECK_FALSE(page->HasUnappliedChanges());
	});

	// Another password
	open.AnswerNext(0);
	std::thread changing([&] { open.Do([&] { page->SetPassword(); }); });
	FillAccount("Set Password", "", "second", "second");
	changing.join();
	CHECK(open.WaitUntil([&] { return open.questions.size() == 3 && !page->IsBusy(); }));
	CHECK(CanLogIn(name, "second"));
	CHECK_FALSE(CanLogIn(name, "s3cret'x"));

	open.Do([&] { page->DropAccount(); });
	CHECK(open.WaitUntil([&] {
		return !page->IsBusy() && std::none_of(page->Accounts().begin(), page->Accounts().end(),
			[&](const Account& account) { return account.userName == name; });
	}));

	// No password is in the output
	open.Do([&] {
		for (const OutputView::Entry& entry : open.workspace->Output()->Entries()) {
			CHECK(entry.action.find("s3cret") == std::string::npos);
			CHECK(entry.action.find("second") == std::string::npos);
		}
	});
	dropAccount();
}


TEST_CASE("Administration: without the rights the page says so")
{
	OpenWorkspace open("no rights");
	UsersPage* page = OpenPage<UsersPage>(open, AdminPageKind::Users);
	open.Do([&] {
		CHECK(page->Accounts().empty());
		CHECK(page->Error().find("denied") != std::string::npos);
		page->DropAccount();
		page->ApplyPrivileges();
	});
	CHECK(open.reviews.empty());
	open.Shoot("admin-no-rights");
}
