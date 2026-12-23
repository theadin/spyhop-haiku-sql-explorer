// Tests of the connection list and the connection dialog
#include <doctest/doctest.h>

#include <Button.h>
#include <CheckBox.h>
#include <TextControl.h>
#include <TextView.h>

#include <string>
#include <thread>

#include "app/AppServices.h"
#include "app/MainWindow.h"
#include "app/home/HomeView.h"
#include "app/support/Question.h"
#include "app/support/TabPanel.h"
#include "tests/app/TestApp.h"
#include "tests/app/WindowPicture.h"

using namespace spyhop;

namespace {

void
SetText(BWindow* window, const char* field, const std::string& text)
{
	dynamic_cast<BTextControl*>(window->FindView(field))->SetText(text.c_str());
}


void
Press(BWindow* window, const char* button)
{
	dynamic_cast<BButton*>(window->FindView(button))->Invoke();
}


std::string
StatusOf(BWindow* window)
{
	return dynamic_cast<BTextView*>(window->FindView("status"))->Text();
}

} // namespace


TEST_CASE("Home: a connection is created, tested, changed and deleted")
{
	MainWindow* window = new MainWindow();
	window->Show();
	HomeView* home = window->Home();
	std::vector<std::string> questions;
	Question::SetResponder([&](const std::string& title, const std::string&, const std::vector<std::string>&) {
		questions.push_back(title);
		return 1;
	});

	// The dialog waits for its answer, so it is opened by another thread
	std::thread opener([&] {
		window->Lock();
		home->NewConnection();
		window->Unlock();
	});
	BWindow* dialog = FindWindow("Set Up Connection");
	REQUIRE(dialog != nullptr);
	REQUIRE(dialog->Lock());
	dynamic_cast<BCheckBox*>(dialog->FindView("store password"))->SetValue(B_CONTROL_OFF);
	SetText(dialog, "name", "Created by a test");
	SetText(dialog, "host", Server().profile.host);
	SetText(dialog, "port", "99999");
	SetText(dialog, "user name", Server().profile.userName);
	SetText(dialog, "password", Server().password);
	Press(dialog, "test");
	dialog->Unlock();

	// A wrong field is explained, and nothing is connected
	CHECK(WaitUntil(dialog, [&] { return StatusOf(dialog).starts_with("The port must be a number"); }));
	REQUIRE(dialog->Lock());
	SetText(dialog, "port", std::to_string(Server().profile.port));
	Press(dialog, "test");
	dialog->Unlock();
	CHECK(WaitUntil(dialog, [&] { return StatusOf(dialog).starts_with("Connected to M"); }));
	REQUIRE(dialog->Lock());
	if (const char* folder = std::getenv("SPYHOP_TEST_SHOTS"))
		CHECK(SaveViewPicture(dialog->ChildAt(0), std::string(folder) + "/dialog.png"));
	Press(dialog, "ok");
	dialog->Unlock();
	opener.join();

	REQUIRE(window->Lock());
	REQUIRE(home->Profiles().size() == 1);
	CHECK(home->Profiles()[0].name == "Created by a test");
	CHECK_FALSE(home->Profiles()[0].storePassword);

	// It is in the file
	const std::optional<std::vector<ConnectionProfile>> saved = AppServices::Get().connections.Load();
	REQUIRE(saved.has_value());
	REQUIRE(saved->size() == 1);
	CHECK((*saved)[0].host == Server().profile.host);

	// Copy, move and delete
	home->Select(0);
	home->DuplicateSelected();
	REQUIRE(home->Profiles().size() == 2);
	CHECK(home->Profiles()[0].id != home->Profiles()[1].id);
	home->Select(1);
	home->MoveSelected(-1);
	CHECK(home->Profiles()[1].name == "Created by a test");
	window->Unlock();
	if (const char* folder = std::getenv("SPYHOP_TEST_SHOTS")) {
		snooze(200000);
		window->Lock();
		CHECK(SaveViewPicture(window->Tabs(), std::string(folder) + "/home.png"));
		window->Unlock();
	}
	REQUIRE(window->Lock());
	home->Select(0);
	home->DeleteSelected();
	home->Select(0);
	home->DeleteSelected();
	CHECK(home->Profiles().empty());
	CHECK(questions == std::vector<std::string>{ "Delete Connection", "Delete Connection" });
	window->Unlock();

	// Close it
	const thread_id thread = window->Thread();
	window->PostMessage(B_QUIT_REQUESTED);
	status_t result;
	wait_for_thread_etc(thread, B_RELATIVE_TIMEOUT, 10000000, &result);
	Question::SetResponder(nullptr);
}
