#pragma once

#include <Window.h>

#include <memory>
#include <optional>
#include <string>

#include "app/support/TaskQueue.h"
#include "core/model/ConnectionProfile.h"

class BMenuBar;

namespace spyhop {

class HomeView;
class ServerConnection;
class TabPanel;
class WorkspaceView;

// The app's main window: a tab with the saved connections, and one tab for each open connection
class MainWindow : public BWindow {
public:
	MainWindow();

	void DispatchMessage(BMessage* message, BHandler* target) override;
	void MessageReceived(BMessage* message) override;
	bool QuitRequested() override;
	void MenusBeginning() override;

	// Opens a connection in a new tab. Asks for the password when it is not saved, and asks what to do when the connection
	// is already open.
	void OpenConnection(const ConnectionProfile& profile);

	// Connects with a known password. Called by OpenConnection, and by the tests.
	void Connect(const ConnectionProfile& profile, const std::string& password, bool savePassword);

	// Asks first, because the result tabs are lost
	void CloseWorkspace(int index);

	HomeView* Home() const { return fHome; }
	TabPanel* Tabs() const { return fTabs; }

	// The workspace that is shown, or null on the first tab
	WorkspaceView* CurrentWorkspace() const;

private:
	BMenuBar* CreateMenuBar();
	void AskPasswordAndConnect(const ConnectionProfile& profile);
	void ShowWorkspace(const std::shared_ptr<ServerConnection>& connection);
	void UpdateTitle();

	std::shared_ptr<TaskQueue> fTasks;
	TabPanel* fTabs;
	HomeView* fHome;
};

} // namespace spyhop
