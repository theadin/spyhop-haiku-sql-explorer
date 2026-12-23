#include "app/SpyhopApp.h"

#include <Alert.h>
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


void
SpyhopApp::ReadyToRun()
{
	fMainWindow = new MainWindow();
	fMainWindow->Show();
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
