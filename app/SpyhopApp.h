#pragma once

#include <Application.h>
#include <Messenger.h>

#include <string>

namespace spyhop {

class MainWindow;

// The application object: opens the main window and answers app-wide requests.
class SpyhopApp : public BApplication {
public:
	SpyhopApp();

	// Where the login plugins of the database driver are: next to the program when it was installed, otherwise the folder it
	// was built with
	static std::string PluginDirectory();

	// Called by Haiku when the app has started
	void ReadyToRun() override;

	// Shows the About window, or brings it to the front when it is open
	void AboutRequested() override;

private:
	// Owned by itself: a BWindow deletes itself when it closes
	MainWindow* fMainWindow;

	// The About window, while there is one
	BMessenger fAboutWindow;
};

} // namespace spyhop
