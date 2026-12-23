#pragma once

#include <Window.h>

class BMenuBar;

namespace spyhop {

// The app's only main window. For now it has a menu and a placeholder; the connection list and the
// workspaces are added in Phase 3.
class MainWindow : public BWindow {
public:
	MainWindow();

private:
	// Creates the File and Help menus
	BMenuBar* CreateMenuBar();
};

} // namespace spyhop
