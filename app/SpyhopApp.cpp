#include "app/SpyhopApp.h"

#include <Alert.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Path.h>
#include <String.h>

#include "app/MainWindow.h"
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
	BString text;
	text.SetToFormat("%s\nVersion %s\n\nA desktop client for MySQL and MariaDB.", AppInfo::kDisplayName,
		AppInfo::kVersion);

	// Passing null to Go() shows the alert without blocking the app. The alert deletes itself.
	BAlert* alert = new BAlert("About Spyhop", text.String(), "OK");
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(nullptr);
}

} // namespace spyhop
