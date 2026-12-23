#include <cstdlib>

#include "app/SpyhopApp.h"
#include "core/db/DbSession.h"

int
main()
{
	// The driver looks for its login plugins here
	spyhop::DbSession::SetPluginDirectory(spyhop::SpyhopApp::PluginDirectory());

	// Runs until the app is asked to quit
	{
		spyhop::SpyhopApp app;
		app.Run();
	}

	// Threads that still wait for a server are not waited for. Ending at once keeps them from using objects that a normal
	// exit deletes; everything the user has is already saved.
	std::_Exit(0);
}
