#pragma once

#include <Application.h>
#include <Window.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/db/DbSession.h"
#include "tests/db/TestServer.h"

namespace spyhop {
class MainWindow;
class SqlTabView;
class WorkspaceView;
}

// Runs the tests in a thread of its own, while the windows run as they do in the app
class TestApp : public BApplication {
public:
	TestApp(int argumentCount, char** arguments);

	void ReadyToRun() override;

	// Windows that close ask the app to quit; it only does when the tests are done
	bool QuitRequested() override { return fIsDone; }

	int ExitCode() const { return fExitCode; }

private:
	static int32 RunTests(void* app);

	const int fArgumentCount;
	char** const fArguments;
	int fExitCode = 1;
	bool fIsDone = false;
};


const TestServer& Server();

// The same server with an account that may do everything
const TestServer& AdminServer();


// Waits until something is true, for at most this many seconds. The window is locked while the condition is looked at.
bool WaitUntil(BWindow* window, const std::function<bool()>& condition, double seconds = 15);


// A window of the app by its title, or null when it does not open within ten seconds
BWindow* FindWindow(const std::string& title);

// A main window with one open connection to the test server. Questions of the app are answered by the test, and a question
// that no answer was prepared for makes the test fail.
class OpenWorkspace {
public:
	// Connections with the same id share their saved tabs and history
	explicit OpenWorkspace(const std::string& connectionId, const TestServer& server = Server());
	~OpenWorkspace();

	// Runs something on the window, which is locked meanwhile
	void Do(const std::function<void()>& action);
	bool WaitUntil(const std::function<bool()>& condition, double seconds = 15);

	// Runs the SQL of the current tab and waits until it is done
	void RunAll(const std::string& sql);
	bool WaitUntilIdle(double seconds = 30);

	spyhop::SqlTabView* Tab() const;

	// The number of the button to press for the next question
	void AnswerNext(int button) { fAnswers.push_back(button); }

	// Saves a picture of the window's tabs in the folder SPYHOP_TEST_SHOTS, when that is set
	void Shoot(const std::string& name);

	// The questions that were asked, as "title: text"
	std::vector<std::string> questions;

	// The SQL that was shown for review, the number of the button to press (0 is Cancel), and what to change in it
	std::vector<std::string> reviews;
	int reviewAnswer = 0;
	std::function<std::string(const std::string& sql)> reviewChange;

	spyhop::MainWindow* window;
	spyhop::WorkspaceView* workspace = nullptr;

private:
	std::vector<int> fAnswers;
};


// Runs statements before a test, and others after it, also when the test failed
class ServerFixture {
public:
	ServerFixture(const std::vector<std::string>& setUp, std::vector<std::string> tearDown);
	~ServerFixture();

	spyhop::DbSession& Session() { return fSession; }

private:
	spyhop::DbSession fSession;
	const std::vector<std::string> fTearDown;
};

