#include "app/MainWindow.h"

#include <Application.h>
#include <LayoutBuilder.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Screen.h>

#include <algorithm>

#include "app/AppServices.h"
#include "app/connection/ConnectionWindow.h"
#include "app/connection/ServerConnection.h"
#include "app/home/HomeView.h"
#include "app/preferences/PreferencesWindow.h"
#include "app/support/Question.h"
#include "app/support/TabPanel.h"
#include "app/support/Worker.h"
#include "app/workspace/SqlTabView.h"
#include "app/workspace/WorkspaceView.h"
#include "core/AppInfo.h"

namespace spyhop {

namespace {

// The size the window opens with, in pixels, unless the screen is smaller
constexpr float kInitialWidth = 1200;
constexpr float kInitialHeight = 800;

} // namespace


MainWindow::MainWindow()
	:
	BWindow(BRect(0, 0, kInitialWidth, kInitialHeight), AppInfo::kDisplayName, B_DOCUMENT_WINDOW,
		B_QUIT_ON_WINDOW_CLOSE | B_AUTO_UPDATE_SIZE_LIMITS),
	fTabs(new TabPanel("connections")),
	fHome(new HomeView())
{
	fTasks = std::make_shared<TaskQueue>(BMessenger(this));

	// The menu above the tabs
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(CreateMenuBar())
		.Add(fTabs);
	fTabs->AddTab(fHome, "Home", false);

	// What the user does in them
	fHome->onOpen = [this](const ConnectionProfile& profile) { OpenConnection(profile); };
	fTabs->onSelected = [this](int) {
		UpdateTitle();
		if (WorkspaceView* workspace = CurrentWorkspace())
			workspace->Activated();
		SaveOpenConnections();
	};
	fTabs->onCloseRequested = [this](int index) { CloseWorkspace(index); };

	// Fit the window to the screen
	const BRect screen = BScreen(this).Frame();
	ResizeTo(std::min(kInitialWidth, screen.Width() - 60), std::min(kInitialHeight, screen.Height() - 80));
	CenterOnScreen();
}


BMenuBar*
MainWindow::CreateMenuBar()
{
	BMenuBar* menuBar = new BMenuBar("menu bar");

	// File menu. Command+Q follows the user's Haiku keymap (Alt or Ctrl).
	BMenu* fileMenu = new BMenu("File");
	fileMenu->AddItem(new BMenuItem("New SQL tab", new BMessage(WorkspaceView::kMessageNewSqlTab), 'T'));
	fileMenu->AddItem(new BMenuItem("Open SQL file…", new BMessage(WorkspaceView::kMessageOpenFile), 'O'));
	fileMenu->AddItem(new BMenuItem("Save", new BMessage(WorkspaceView::kMessageSaveFile), 'S'));
	fileMenu->AddItem(new BMenuItem("Save as…", new BMessage(WorkspaceView::kMessageSaveFileAs), 'S', B_SHIFT_KEY));
	fileMenu->AddItem(new BMenuItem("Close SQL tab", new BMessage(WorkspaceView::kMessageCloseSqlTab), 'W'));
	fileMenu->AddSeparatorItem();
	fileMenu->AddItem(new BMenuItem("Preferences…", new BMessage(kMessagePreferences), ','));
	fileMenu->AddSeparatorItem();
	BMenuItem* quitItem = new BMenuItem("Quit", new BMessage(B_QUIT_REQUESTED), 'Q');
	fileMenu->AddItem(quitItem);
	menuBar->AddItem(fileMenu);

	// Edit menu
	BMenu* editMenu = new BMenu("Edit");
	editMenu->AddItem(new BMenuItem("Find…", new BMessage(WorkspaceView::kMessageFind), 'F'));
	editMenu->AddItem(new BMenuItem("Find next", new BMessage(WorkspaceView::kMessageFindNext), 'G'));
	editMenu->AddItem(new BMenuItem("Find previous", new BMessage(WorkspaceView::kMessageFindPrevious), 'G', B_SHIFT_KEY));
	editMenu->AddItem(new BMenuItem("Find columns of the result", new BMessage(WorkspaceView::kMessageFilterColumns), 'F',
		B_SHIFT_KEY));
	menuBar->AddItem(editMenu);

	// Query menu
	BMenu* queryMenu = new BMenu("Query");
	queryMenu->AddItem(new BMenuItem("Execute all", new BMessage(WorkspaceView::kMessageExecuteAll), B_RETURN, B_SHIFT_KEY));
	queryMenu->AddItem(new BMenuItem("Execute current statement", new BMessage(WorkspaceView::kMessageExecuteCurrent), B_RETURN));
	queryMenu->AddItem(new BMenuItem("Stop", new BMessage(WorkspaceView::kMessageStop), '.'));
	queryMenu->AddItem(new BMenuItem("Explain", new BMessage(WorkspaceView::kMessageExplain), 'E'));
	queryMenu->AddItem(new BMenuItem("Tips", new BMessage(WorkspaceView::kMessageTips), 'I'));
	queryMenu->AddSeparatorItem();
	queryMenu->AddItem(new BMenuItem("Commit", new BMessage(WorkspaceView::kMessageCommit)));
	queryMenu->AddItem(new BMenuItem("Roll back", new BMessage(WorkspaceView::kMessageRollback)));
	queryMenu->AddSeparatorItem();
	queryMenu->AddItem(new BMenuItem("Show suggestions", new BMessage(WorkspaceView::kMessageSuggest), B_SPACE));
	queryMenu->AddItem(new BMenuItem("Comment or uncomment lines", new BMessage(WorkspaceView::kMessageToggleComment), '/'));
	queryMenu->AddItem(new BMenuItem("Duplicate line or selection", new BMessage(WorkspaceView::kMessageDuplicateLine), 'D'));
	menuBar->AddItem(queryMenu);

	// Server menu
	BMenu* serverMenu = new BMenu("Server");
	serverMenu->AddItem(new BMenuItem("Server status", new BMessage(WorkspaceView::kMessageServerStatus)));
	serverMenu->AddItem(new BMenuItem("Client connections", new BMessage(WorkspaceView::kMessageProcesses)));
	serverMenu->AddItem(new BMenuItem("Users and privileges", new BMessage(WorkspaceView::kMessageUsers)));
	serverMenu->AddItem(new BMenuItem("System variables", new BMessage(WorkspaceView::kMessageVariables)));
	serverMenu->AddSeparatorItem();
	serverMenu->AddItem(new BMenuItem("Data export", new BMessage(WorkspaceView::kMessageExport)));
	serverMenu->AddItem(new BMenuItem("Data import", new BMessage(WorkspaceView::kMessageImport)));
	menuBar->AddItem(serverMenu);

	// Help menu
	BMenu* helpMenu = new BMenu("Help");
	BMenuItem* aboutItem = new BMenuItem("About Spyhop", new BMessage(B_ABOUT_REQUESTED));
	aboutItem->SetTarget(be_app);
	helpMenu->AddItem(aboutItem);
	menuBar->AddItem(helpMenu);

	return menuBar;
}


void
MainWindow::MenusBeginning()
{
	// The menus of the SQL tab are filled when they open. This is also called for them.
	if (WorkspaceView* workspace = CurrentWorkspace())
		workspace->MenusBeginning();

	// These commands need an open connection
	const bool hasWorkspace = CurrentWorkspace() != nullptr;
	for (const uint32 what : { WorkspaceView::kMessageNewSqlTab, WorkspaceView::kMessageOpenFile,
			WorkspaceView::kMessageSaveFile, WorkspaceView::kMessageSaveFileAs, WorkspaceView::kMessageCloseSqlTab,
			WorkspaceView::kMessageExecuteAll, WorkspaceView::kMessageExecuteCurrent, WorkspaceView::kMessageStop,
			WorkspaceView::kMessageExplain, WorkspaceView::kMessageTips, WorkspaceView::kMessageToggleComment, WorkspaceView::kMessageDuplicateLine,
			WorkspaceView::kMessageSuggest, WorkspaceView::kMessageFind, WorkspaceView::kMessageFindNext,
			WorkspaceView::kMessageFindPrevious, WorkspaceView::kMessageFilterColumns,
			WorkspaceView::kMessageServerStatus, WorkspaceView::kMessageProcesses, WorkspaceView::kMessageUsers,
			WorkspaceView::kMessageVariables, WorkspaceView::kMessageExport, WorkspaceView::kMessageImport }) {
		if (BMenuItem* item = KeyMenuBar()->FindItem(what))
			item->SetEnabled(hasWorkspace);
	}

	// Commit and Roll back need a transaction
	const SqlTabView* tab = hasWorkspace ? CurrentWorkspace()->CurrentTab() : nullptr;
	for (const uint32 what : { WorkspaceView::kMessageCommit, WorkspaceView::kMessageRollback }) {
		if (BMenuItem* item = KeyMenuBar()->FindItem(what))
			item->SetEnabled(tab != nullptr && !tab->IsBusy() && tab->Transaction().IsActive());
	}
}


void
MainWindow::DispatchMessage(BMessage* message, BHandler* target)
{
	// F5 runs the script and F3 goes to the next match. Menu shortcuts always need the Command key, so they are handled here.
	int32 key = 0;
	if (message->what == B_KEY_DOWN && message->FindInt32("key", &key) == B_OK && (key == B_F5_KEY || key == B_F3_KEY)
		&& CurrentWorkspace() != nullptr) {
		PostMessage(key == B_F5_KEY ? WorkspaceView::kMessageExecuteAll
			: (modifiers() & B_SHIFT_KEY) != 0 ? WorkspaceView::kMessageFindPrevious : WorkspaceView::kMessageFindNext);
		return;
	}
	BWindow::DispatchMessage(message, target);
}


void
MainWindow::MessageReceived(BMessage* message)
{
	if (message->what == TaskQueue::kMessageRunTasks) {
		fTasks->RunAll();
		return;
	}
	if (message->what == kMessageReopenConnections) {
		ReopenConnections();
		return;
	}
	if (message->what == kMessagePreferences) {
		EditPreferences();
		return;
	}
	if (message->what == kMessageSettingsChanged) {
		for (WorkspaceView* workspace : Workspaces()) {
			for (SqlTabView* tab : workspace->SqlTabs())
				tab->UpdateRowLimitLabel();
		}
		return;
	}

	// The menu's commands belong to the workspace that is shown
	if (WorkspaceView* workspace = CurrentWorkspace()) {
		if (workspace->HandleCommand(message))
			return;
	}
	BWindow::MessageReceived(message);
}


void
MainWindow::EditPreferences()
{
	AppServices& services = AppServices::Get();
	const std::optional<AppSettings> edited = PreferencesWindow::Edit(this, services.settings);
	if (!edited)
		return;

	// They are used from now on, also when they cannot be kept for the next time
	services.settings = *edited;
	if (!services.settingsStore.Save(services.settings)) {
		Question::Warn("Preferences", "The preferences could not be saved. They are used until you quit "
			+ std::string(AppInfo::kDisplayName) + ".");
	}
	PostMessage(kMessageSettingsChanged);
}


bool
MainWindow::QuitRequested()
{
	// What would be lost, connection by connection
	const std::vector<WorkspaceView*> workspaces = Workspaces();
	std::string unsaved;
	for (const WorkspaceView* workspace : workspaces) {
		const std::string work = workspace->UnsavedWork();
		if (!work.empty())
			unsaved += "\n\n" + workspace->Connection().Profile().name + ":" + work;
	}
	const std::string text = std::string("Quit ") + AppInfo::kDisplayName + "?" + unsaved;

	// With an open connection the user can choose what comes back
	AppServices& services = AppServices::Get();
	AppSettings& settings = services.settings;
	if (workspaces.empty()) {
		if (!Question::Confirm("Quit", text, "Quit"))
			return false;
	} else {
		std::vector<Question::Choice> choices = {
			{ "Re-open the open connections the next time", settings.reopenConnections,
				"Spyhop connects again when it starts, and asks for passwords that are not saved" },
			{ "Re-open their results too", settings.reopenResults,
				"The rows are kept in a file on this computer. Very large results are left out.", true } };
		if (!Question::ConfirmWithChoices(this, "Quit", text, "Quit", choices))
			return false;
		const bool withResults = choices[0].isChecked && choices[1].isChecked;
		if (choices[0].isChecked != settings.reopenConnections || withResults != settings.reopenResults) {
			settings.reopenConnections = choices[0].isChecked;
			settings.reopenResults = withResults;
			services.settingsStore.Save(settings);
		}
	}

	// The SQL tabs of every connection come back the next time it is opened
	for (WorkspaceView* workspace : workspaces) {
		workspace->Closing();
		workspace->SaveResults(false);
	}

	// While the old connections are still being opened, the old list stays
	if (!settings.reopenConnections) {
		services.openConnections.Clear();
	} else if (!fReopening) {
		services.openConnections.Save(CurrentConnections());
	}
	services.results.DeleteExcept(settings.reopenConnections && settings.reopenResults
		? services.openConnections.Load().connectionIds : std::vector<std::string>());
	fTracksConnections = false;
	return true;
}


std::vector<WorkspaceView*>
MainWindow::Workspaces() const
{
	std::vector<WorkspaceView*> workspaces;
	for (int i = 0; i < fTabs->CountTabs(); i++) {
		if (WorkspaceView* workspace = dynamic_cast<WorkspaceView*>(fTabs->ContentAt(i)))
			workspaces.push_back(workspace);
	}
	return workspaces;
}


WorkspaceView*
MainWindow::CurrentWorkspace() const
{
	return dynamic_cast<WorkspaceView*>(fTabs->SelectedContent());
}


void
MainWindow::OpenConnection(const ConnectionProfile& profile)
{
	// Is it already open in a tab?
	for (int i = 0; i < fTabs->CountTabs(); i++) {
		WorkspaceView* workspace = dynamic_cast<WorkspaceView*>(fTabs->ContentAt(i));
		if (workspace == nullptr || workspace->Connection().Profile().id != profile.id)
			continue;
		const int answer = Question::Ask("Open Connection", "\"" + profile.name + "\" is already open.",
			{ "Cancel", "Open new connection", "Switch to tab" });
		if (answer == 0)
			return;
		if (answer == 2) {
			fTabs->Select(i);
			return;
		}
		break;
	}

	FindPasswordAndConnect(profile, nullptr);
}


void
MainWindow::FindPasswordAndConnect(const ConnectionProfile& profile, const Connected& connected)
{
	// The key store can ask the user for permission, so it is read in the background
	if (!profile.storePassword) {
		AskPasswordAndConnect(profile, connected);
		return;
	}
	fHome->ShowProgress("Reading the password of " + profile.name + "…");
	RunInBackground([this, tasks = fTasks, profile, connected] {
		const std::optional<std::string> password = AppServices::Get().passwords.Load(profile.id);
		tasks->Post([this, profile, password, connected] {
			if (password)
				Connect(profile, *password, false, connected);
			else
				AskPasswordAndConnect(profile, connected);
		});
	});
}


void
MainWindow::AskPasswordAndConnect(const ConnectionProfile& profile, const Connected& connected)
{
	// Nothing is loading while the user types
	fHome->SetStatus("");
	bool shouldSave = profile.storePassword;
	const std::optional<std::string> password = PasswordWindow::Ask(this, profile, shouldSave);
	if (password) {
		Connect(profile, *password, shouldSave, connected);
		return;
	}
	if (connected)
		connected(nullptr, std::nullopt);
}


void
MainWindow::Connect(const ConnectionProfile& profile, const std::string& password, bool savePassword, Connected connected)
{
	fHome->ShowProgress("Connecting to " + profile.name + "…");
	RunInBackground([this, tasks = fTasks, profile, password, savePassword, connected] {
		try {
			const std::shared_ptr<ServerConnection> connection = ServerConnection::Open(profile, password);
			tasks->Post([this, connection, connected] {
				WorkspaceView* workspace = ShowWorkspace(connection);
				if (connected)
					connected(workspace, std::nullopt);
				else
					workspace->Opened();
			});
		} catch (const std::exception& error) {
			tasks->Post([this, name = profile.name, message = std::string(error.what()), connected] {
				fHome->SetStatus("Cannot connect to " + name + ": " + message, true);
				if (connected)
					connected(nullptr, message);
				else
					Question::Warn("Cannot connect to " + name, message);
			});
			return;
		}

		// Save a password only after it has worked
		if (savePassword && AppServices::Get().passwords.Save(profile.id, profile.Summary(), password))
			tasks->Post([this, id = profile.id] { fHome->SetPasswordStored(id); });
	});
}


WorkspaceView*
MainWindow::ShowWorkspace(const std::shared_ptr<ServerConnection>& connection)
{
	fHome->SetStatus("");
	WorkspaceView* workspace = new WorkspaceView(connection);
	fTabs->AddTab(workspace, connection->Profile().name);
	fTabs->Select(fTabs->CountTabs() - 1);
	SaveOpenConnections();
	return workspace;
}


// #pragma mark - Opening the connections of the last time


void
MainWindow::ReopenConnections()
{
	Reopening reopening;
	if (AppServices::Get().settings.reopenConnections)
		reopening.connections = AppServices::Get().openConnections.Load();
	fReopening = std::move(reopening);
	ReopenNext();
}


void
MainWindow::ReopenNext()
{
	// One after another, so two questions for a password never show at the same time
	while (fReopening->next < fReopening->connections.connectionIds.size()) {
		const std::string& id = fReopening->connections.connectionIds[fReopening->next++];
		const std::vector<ConnectionProfile>& profiles = fHome->Profiles();
		const auto profile = std::find_if(profiles.begin(), profiles.end(),
			[&](const ConnectionProfile& candidate) { return candidate.id == id; });

		// It was deleted since
		if (profile == profiles.end()) {
			fReopening->workspaces.push_back(nullptr);
			continue;
		}
		FindPasswordAndConnect(*profile, [this, name = profile->name](WorkspaceView* workspace,
				const std::optional<std::string>& error) {
			fReopening->workspaces.push_back(workspace);
			if (error)
				fReopening->errors += "\n\n" + name + ": " + *error;
			if (workspace != nullptr)
				workspace->Opened(AppServices::Get().settings.reopenResults);
			ReopenNext();
		});
		return;
	}
	ReopenFinished();
}


void
MainWindow::ReopenFinished()
{
	// A tab can have been closed meanwhile
	const Reopening reopened = *fReopening;
	fReopening.reset();
	std::vector<bool> isOpen;
	bool isOneShown = fTabs->Selection() <= 0;
	for (const WorkspaceView* workspace : reopened.workspaces) {
		isOpen.push_back(workspace != nullptr && fTabs->IndexOf(workspace) >= 0);
		isOneShown |= isOpen.back() && workspace == fTabs->SelectedContent();
	}

	// Show the tab that was shown the last time, unless the user has opened another connection
	if (!reopened.workspaces.empty() && isOneShown) {
		const int index = OpenConnections::ToShow(isOpen, reopened.connections.selected);
		fTabs->Select(index < 0 ? 0 : fTabs->IndexOf(reopened.workspaces[index]));
	}

	// From now on the list follows the tabs
	fTracksConnections = true;
	SaveOpenConnections();
	if (!reopened.errors.empty()) {
		Question::Warn("Cannot re-open connections", "These connections could not be opened again:" + reopened.errors);
	}
}


OpenConnections
MainWindow::CurrentConnections() const
{
	OpenConnections connections;
	for (const WorkspaceView* workspace : Workspaces()) {
		if (workspace == fTabs->SelectedContent())
			connections.selected = static_cast<int>(connections.connectionIds.size());
		connections.connectionIds.push_back(workspace->Connection().Profile().id);
	}
	return connections;
}


void
MainWindow::SaveOpenConnections()
{
	// Also while the app runs, for the case that the app or the computer stops
	if (!fTracksConnections || !AppServices::Get().settings.reopenConnections)
		return;
	const OpenConnections connections = CurrentConnections();
	if (fSavedConnections != connections && AppServices::Get().openConnections.Save(connections))
		fSavedConnections = connections;
}


void
MainWindow::CloseWorkspace(int index)
{
	WorkspaceView* workspace = dynamic_cast<WorkspaceView*>(fTabs->ContentAt(index));
	if (workspace == nullptr)
		return;
	const std::string unsaved = workspace->UnsavedWork();
	if (!Question::Confirm("Close Connection", "Close the connection \"" + workspace->Connection().Profile().name + "\"?"
			+ (unsaved.empty() ? "" : "\n" + unsaved), "Close")) {
		return;
	}
	workspace->Closing();
	const std::string id = workspace->Connection().Profile().id;
	fTabs->RemoveTab(index);
	SaveOpenConnections();

	// Its results do not come back when it is opened by hand, so they are not kept
	const std::vector<std::string> openIds = CurrentConnections().connectionIds;
	if (std::find(openIds.begin(), openIds.end(), id) == openIds.end())
		RunInBackground([id] { AppServices::Get().results.Delete(id); });
}


void
MainWindow::UpdateTitle()
{
	const WorkspaceView* workspace = CurrentWorkspace();
	if (workspace == nullptr) {
		SetTitle(AppInfo::kDisplayName);
		return;
	}
	const ConnectionProfile& profile = workspace->Connection().Profile();
	SetTitle((profile.name + " (" + profile.Summary() + ") - " + AppInfo::kDisplayName).c_str());
}

} // namespace spyhop
