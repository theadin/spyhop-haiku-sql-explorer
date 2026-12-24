#include "app/MainWindow.h"

#include <Application.h>
#include <LayoutBuilder.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Screen.h>

#include "app/AppServices.h"
#include "app/connection/ConnectionWindow.h"
#include "app/connection/ServerConnection.h"
#include "app/home/HomeView.h"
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

	// The menu's commands belong to the workspace that is shown
	if (WorkspaceView* workspace = CurrentWorkspace()) {
		if (workspace->HandleCommand(message))
			return;
	}
	BWindow::MessageReceived(message);
}


bool
MainWindow::QuitRequested()
{
	// What would be lost, connection by connection
	std::string unsaved;
	for (int i = 0; i < fTabs->CountTabs(); i++) {
		const WorkspaceView* workspace = dynamic_cast<WorkspaceView*>(fTabs->ContentAt(i));
		const std::string work = workspace != nullptr ? workspace->UnsavedWork() : "";
		if (!work.empty())
			unsaved += "\n\n" + workspace->Connection().Profile().name + ":" + work;
	}
	if (!Question::Confirm("Quit", std::string("Quit ") + AppInfo::kDisplayName + "?" + unsaved, "Quit"))
		return false;

	// The SQL tabs of every connection come back the next time
	for (int i = 0; i < fTabs->CountTabs(); i++) {
		if (WorkspaceView* workspace = dynamic_cast<WorkspaceView*>(fTabs->ContentAt(i)))
			workspace->Closing();
	}
	return true;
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

	// The key store can ask the user for permission, so it is read in the background
	if (!profile.storePassword) {
		AskPasswordAndConnect(profile);
		return;
	}
	fHome->SetStatus("Reading the password of " + profile.name + "…");
	RunInBackground([this, tasks = fTasks, profile] {
		const std::optional<std::string> password = AppServices::Get().passwords.Load(profile.id);
		tasks->Post([this, profile, password] {
			if (password)
				Connect(profile, *password, false);
			else
				AskPasswordAndConnect(profile);
		});
	});
}


void
MainWindow::AskPasswordAndConnect(const ConnectionProfile& profile)
{
	bool shouldSave = profile.storePassword;
	const std::optional<std::string> password = PasswordWindow::Ask(this, profile, shouldSave);
	if (password)
		Connect(profile, *password, shouldSave);
	else
		fHome->SetStatus("");
}


void
MainWindow::Connect(const ConnectionProfile& profile, const std::string& password, bool savePassword)
{
	fHome->SetStatus("Connecting to " + profile.name + "…");
	RunInBackground([this, tasks = fTasks, profile, password, savePassword] {
		try {
			const std::shared_ptr<ServerConnection> connection = ServerConnection::Open(profile, password);
			tasks->Post([this, connection] { ShowWorkspace(connection); });
		} catch (const std::exception& error) {
			tasks->Post([this, name = profile.name, message = std::string(error.what())] {
				fHome->SetStatus("Cannot connect to " + name + ": " + message, true);
				Question::Warn("Cannot connect to " + name, message);
			});
			return;
		}

		// Save a password only after it has worked
		if (savePassword && AppServices::Get().passwords.Save(profile.id, profile.Summary(), password))
			tasks->Post([this, id = profile.id] { fHome->SetPasswordStored(id); });
	});
}


void
MainWindow::ShowWorkspace(const std::shared_ptr<ServerConnection>& connection)
{
	fHome->SetStatus("");
	WorkspaceView* workspace = new WorkspaceView(connection);
	fTabs->AddTab(workspace, connection->Profile().name);
	fTabs->Select(fTabs->CountTabs() - 1);
	workspace->Opened();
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
	fTabs->RemoveTab(index);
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
