#pragma once

#include <Application.h>

namespace spyhop {

class MainWindow;

// The application object: opens the main window and answers app-wide requests.
class SpyhopApp : public BApplication {
public:
	SpyhopApp();

	// Called by Haiku when the app has started
	void ReadyToRun() override;

	// Shows the About window
	void AboutRequested() override;

private:
	// Owned by itself: a BWindow deletes itself when it closes
	MainWindow* fMainWindow;
};

} // namespace spyhop
