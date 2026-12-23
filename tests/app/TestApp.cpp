// Crashes are reported by CrashReport.cpp, which also says where they happened
#define DOCTEST_CONFIG_NO_POSIX_SIGNALS
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "tests/app/TestApp.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include "app/AppServices.h"
#include "app/MainWindow.h"
#include "app/editor/SqlEditor.h"
#include "app/support/Question.h"
#include "app/support/TabPanel.h"
#include "app/workspace/SqlTabView.h"
#include "app/workspace/SqlTextWindow.h"
#include "app/workspace/WorkspaceView.h"
#include "tests/app/CrashReport.h"
#include "tests/app/WindowPicture.h"

using namespace spyhop;


// #pragma mark - TestApp


TestApp::TestApp(int argumentCount, char** arguments)
	:
	BApplication("application/x-vnd.Spyhop-WindowTests"),
	fArgumentCount(argumentCount),
	fArguments(arguments)
{
}


void
TestApp::ReadyToRun()
{
	resume_thread(spawn_thread(RunTests, "tests", B_NORMAL_PRIORITY, this));
}


int32
TestApp::RunTests(void* data)
{
	TestApp* app = static_cast<TestApp*>(data);
	app->fExitCode = doctest::Context(app->fArgumentCount, app->fArguments).run();
	app->fIsDone = true;
	app->PostMessage(B_QUIT_REQUESTED);
	return 0;
}


// #pragma mark - Helpers


const TestServer&
Server()
{
	static const TestServer server = TestServer::FromEnvironment();
	return server;
}


const TestServer&
AdminServer()
{
	static const TestServer server = TestServer::AdminFromEnvironment();
	return server;
}


bool
WaitUntil(BWindow* window, const std::function<bool()>& condition, double seconds)
{
	const bigtime_t end = system_time() + static_cast<bigtime_t>(seconds * 1000000);
	while (system_time() < end) {
		if (window->LockWithTimeout(1000000) == B_OK) {
			const bool isTrue = condition();
			window->Unlock();
			if (isTrue)
				return true;
		}
		snooze(20000);
	}
	return false;
}


BWindow*
FindWindow(const std::string& title)
{
	const bigtime_t end = system_time() + 10000000;
	while (system_time() < end) {
		for (int32 i = 0; i < be_app->CountWindows(); i++) {
			BWindow* window = be_app->WindowAt(i);
			if (window == nullptr || window->LockWithTimeout(50000) != B_OK)
				continue;
			const bool isFound = title == window->Title();
			window->Unlock();
			if (isFound)
				return window;
		}
		snooze(20000);
	}
	return nullptr;
}


OpenWorkspace::OpenWorkspace(const std::string& connectionId, const TestServer& server)
{
	// The answers come from the test. These functions are called on the window's thread.
	Question::SetResponder([this](const std::string& title, const std::string& text, const std::vector<std::string>&) {
		questions.push_back(title + ": " + text);
		if (fAnswers.empty()) {
			FAIL_CHECK("Unexpected question: " << questions.back());
			return 0;
		}
		const int answer = fAnswers.front();
		fAnswers.erase(fAnswers.begin());
		return answer;
	});
	ReviewWindow::SetResponder([this](const std::string&, std::string& sql) {
		reviews.push_back(sql);
		if (reviewChange)
			sql = reviewChange(sql);
		return reviewAnswer;
	});

	ConnectionProfile profile = server.profile;
	profile.id = connectionId;
	profile.name = "Test server";
	window = new MainWindow();
	window->Show();
	Do([&] { window->Connect(profile, server.password, false); });
	REQUIRE(WaitUntil([&] { return window->CurrentWorkspace() != nullptr; }));
	Do([&] { workspace = window->CurrentWorkspace(); });
}


OpenWorkspace::~OpenWorkspace()
{
	// Close it as the user does, and wait until the window is gone
	const thread_id thread = window->Thread();
	fAnswers = { 1 };
	window->PostMessage(B_QUIT_REQUESTED);
	status_t result;
	wait_for_thread_etc(thread, B_RELATIVE_TIMEOUT, 10000000, &result);
	Question::SetResponder(nullptr);
	ReviewWindow::SetResponder(nullptr);
}


void
OpenWorkspace::Do(const std::function<void()>& action)
{
	REQUIRE(window->LockWithTimeout(20000000) == B_OK);
	action();
	window->Unlock();
}


bool
OpenWorkspace::WaitUntil(const std::function<bool()>& condition, double seconds)
{
	return ::WaitUntil(window, condition, seconds);
}


SqlTabView*
OpenWorkspace::Tab() const
{
	return workspace->CurrentTab();
}


bool
OpenWorkspace::WaitUntilIdle(double seconds)
{
	return WaitUntil([&] { return !Tab()->IsBusy(); }, seconds);
}


void
OpenWorkspace::RunAll(const std::string& sql)
{
	Do([&] {
		Tab()->Editor()->SetSql(sql);
		Tab()->ExecuteAll();
	});
	REQUIRE(WaitUntilIdle());
}


void
OpenWorkspace::Shoot(const std::string& name)
{
	const char* folder = std::getenv("SPYHOP_TEST_SHOTS");
	if (folder == nullptr)
		return;

	Do([&] { CHECK(SaveViewPicture(window->Tabs(), std::string(folder) + "/" + name + ".png")); });
}


ServerFixture::ServerFixture(const std::vector<std::string>& setUp, std::vector<std::string> tearDown)
	:
	fSession(Server().profile, Server().password),
	fTearDown(std::move(tearDown))
{
	for (const std::string& statement : setUp)
		fSession.Query(statement);
}


ServerFixture::~ServerFixture()
{
	for (const std::string& statement : fTearDown) {
		try {
			fSession.Query(statement);
		} catch (const std::exception& error) {
			std::fprintf(stderr, "Clean-up failed: %s: %s\n", statement.c_str(), error.what());
		}
	}
}


int
main(int argumentCount, char** arguments)
{
	InstallCrashReport();

	// The tests create and drop things, so they only run in a schema that was made for them
	if (Server().profile.host.empty() || !Server().profile.defaultSchema->starts_with("spyhop_test")) {
		std::fprintf(stderr, "Use tools/app-tests.sh, which sets the server and a schema named \"spyhop_test…\".\n");
		return 2;
	}

	// Never the user's own files
	char folder[] = "/tmp/spyhop-tests-XXXXXX";
	if (mkdtemp(folder) == nullptr)
		return 2;
	setenv("SPYHOP_DATA_DIRECTORY", folder, 1);

	DbSession::SetPluginDirectory(SPYHOP_PLUGIN_DIRECTORY);
	int exitCode;
	{
		TestApp app(argumentCount, arguments);
		app.Run();
		exitCode = app.ExitCode();
	}
	std::error_code error;
	std::filesystem::remove_all(folder, error);
	std::fflush(nullptr);
	std::_Exit(exitCode);
}
