#pragma once

#include <Window.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/support/TaskQueue.h"
#include "core/model/ConnectionProfile.h"
#include "core/store/OpenConnectionsStore.h"

class BMenuBar;

namespace spyhop {

class HomeView;
class ServerConnection;
class TabPanel;
class WorkspaceView;

// The app's main window: a tab with the saved connections, and one tab for each open connection
class MainWindow : public BWindow {
public:
	// Opens the connections of the last time again, when the user wanted that. Sent once, when the app has started.
	static constexpr uint32 kMessageReopenConnections = 'mreo';

	// The settings were changed, here or in an SQL tab: the tabs show the ones that are in use now
	static constexpr uint32 kMessageSettingsChanged = 'mset';

	MainWindow();

	void DispatchMessage(BMessage* message, BHandler* target) override;
	void MessageReceived(BMessage* message) override;
	bool QuitRequested() override;
	void MenusBeginning() override;

	// Opens a connection in a new tab. Asks for the password when it is not saved, and asks what to do when the connection
	// is already open.
	void OpenConnection(const ConnectionProfile& profile);

	// Called when an attempt to connect has ended, with the new tab, or with the error, or with neither when the user
	// cancelled the question for the password
	using Connected = std::function<void(WorkspaceView* workspace, const std::optional<std::string>& error)>;

	// Connects with a known password. Called by OpenConnection, and by the tests. Without the function an error is shown.
	void Connect(const ConnectionProfile& profile, const std::string& password, bool savePassword,
		Connected connected = nullptr);

	// Asks first, because the result tabs are lost
	void CloseWorkspace(int index);

	HomeView* Home() const { return fHome; }
	TabPanel* Tabs() const { return fTabs; }

	// The workspace that is shown, or null on the first tab
	WorkspaceView* CurrentWorkspace() const;

private:
	static constexpr uint32 kMessagePreferences = 'mprf';

	void EditPreferences();
	BMenuBar* CreateMenuBar();
	void FindPasswordAndConnect(const ConnectionProfile& profile, const Connected& connected);
	void AskPasswordAndConnect(const ConnectionProfile& profile, const Connected& connected);
	WorkspaceView* ShowWorkspace(const std::shared_ptr<ServerConnection>& connection);
	std::vector<WorkspaceView*> Workspaces() const;

	// ---- Opening the connections of the last time ----

	void ReopenConnections();
	void ReopenNext();
	void ReopenFinished();
	OpenConnections CurrentConnections() const;
	void SaveOpenConnections();
	void UpdateTitle();

	std::shared_ptr<TaskQueue> fTasks;
	TabPanel* fTabs;
	HomeView* fHome;

	struct Reopening {
		OpenConnections connections;
		size_t next = 0;
		// One for each connection; null when it could not be opened
		std::vector<WorkspaceView*> workspaces;
		std::string errors;
	};
	std::optional<Reopening> fReopening;

	// The list in the file follows the tabs, but not before the old list was used
	bool fTracksConnections = false;
	std::optional<OpenConnections> fSavedConnections;
};

} // namespace spyhop
