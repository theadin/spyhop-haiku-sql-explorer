#include "app/SpyhopApp.h"

#include <Entry.h>
#include <FindDirectory.h>
#include <Path.h>

#include "app/MainWindow.h"
#include "app/about/AboutWindow.h"
#include "core/AppInfo.h"

namespace spyhop {

SpyhopApp::SpyhopApp()
	:
	BApplication(AppInfo::kSignature),
	fMainWindow(nullptr)
{
}


std::string
SpyhopApp::PluginDirectory()
{
	// This is asked before the app object exists, so the path comes from the program file and not from be_roster
	char program[B_PATH_NAME_LENGTH];
	if (find_path(B_APP_IMAGE_SYMBOL, B_FIND_PATH_IMAGE_PATH, nullptr, program, sizeof(program)) != B_OK)
		return SPYHOP_PLUGIN_DIRECTORY;
	BPath path(program);
	path.GetParent(&path);
	path.Append("lib/plugin");
	return BEntry(path.Path()).Exists() ? path.Path() : SPYHOP_PLUGIN_DIRECTORY;
}


void
SpyhopApp::ReadyToRun()
{
	fMainWindow = new MainWindow();
	fMainWindow->Show();
	fMainWindow->PostMessage(MainWindow::kMessageReopenConnections);
}


void
SpyhopApp::AboutRequested()
{
	// One that is already open
	if (fAboutWindow.LockTarget()) {
		BLooper* looper = nullptr;
		fAboutWindow.Target(&looper);
		static_cast<BWindow*>(looper)->Activate();
		looper->Unlock();
		return;
	}

	// The window deletes itself when it is closed
	AboutWindow* window = new AboutWindow();
	fAboutWindow = BMessenger(window);
	window->Show();
}

} // namespace spyhop
