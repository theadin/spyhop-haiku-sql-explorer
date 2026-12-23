#include "app/MainWindow.h"

#include <Application.h>
#include <LayoutBuilder.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <StringView.h>

#include "core/AppInfo.h"

namespace spyhop {

namespace {

// Where the window opens the first time, in screen pixels
const BRect kInitialFrame(80, 80, 1080, 780);

} // namespace


MainWindow::MainWindow()
	:
	BWindow(kInitialFrame, AppInfo::kDisplayName, B_DOCUMENT_WINDOW,
		B_QUIT_ON_WINDOW_CLOSE | B_AUTO_UPDATE_SIZE_LIMITS)
{
	// Placeholder until the connection list exists
	BStringView* placeholder = new BStringView("placeholder", "There are no connections yet.");
	placeholder->SetAlignment(B_ALIGN_CENTER);
	placeholder->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	// Menu bar at the top, placeholder centred in the rest of the window
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(CreateMenuBar())
		.AddGroup(B_VERTICAL)
			.SetInsets(B_USE_WINDOW_SPACING)
			.AddGlue()
			.Add(placeholder)
			.AddGlue()
		.End();
}


BMenuBar*
MainWindow::CreateMenuBar()
{
	BMenuBar* menuBar = new BMenuBar("menu bar");

	// File menu. Command+Q follows the user's Haiku keymap (Alt or Ctrl).
	BMenu* fileMenu = new BMenu("File");
	BMenuItem* quitItem = new BMenuItem("Quit", new BMessage(B_QUIT_REQUESTED), 'Q');
	quitItem->SetTarget(be_app);
	fileMenu->AddItem(quitItem);
	menuBar->AddItem(fileMenu);

	// Help menu
	BMenu* helpMenu = new BMenu("Help");
	BMenuItem* aboutItem = new BMenuItem("About Spyhop", new BMessage(B_ABOUT_REQUESTED));
	aboutItem->SetTarget(be_app);
	helpMenu->AddItem(aboutItem);
	menuBar->AddItem(helpMenu);

	return menuBar;
}

} // namespace spyhop
