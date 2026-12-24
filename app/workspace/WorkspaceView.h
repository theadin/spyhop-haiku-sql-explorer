#pragma once

#include <FilePanel.h>
#include <GroupView.h>
#include <MessageRunner.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/navigator/NavigatorTree.h"
#include "core/store/SessionStore.h"

class BSplitView;

namespace spyhop {

class HistoryView;
class NavigatorView;
class OutputView;
class ServerConnection;
class SnippetsView;
class SqlTabView;
class TableDesignerView;
class TabPanel;
class TaskQueue;
class WorkspaceDocument;
class AdminPage;
enum class AdminPageKind;

// Everything of one open connection: the navigator, the SQL tabs, and the output and history below them
class WorkspaceView : public BGroupView {
public:
	// The commands of the main menu
	enum : uint32 {
		kMessageNewSqlTab = 'wnew',
		kMessageOpenFile = 'wopn',
		kMessageSaveFile = 'wsav',
		kMessageSaveFileAs = 'wsva',
		kMessageCloseSqlTab = 'wcls',
		kMessageExecuteAll = 'wall',
		kMessageExecuteCurrent = 'wcur',
		kMessageStop = 'wstp',
		kMessageExplain = 'wexp',
		kMessageTips = 'wtip',
		kMessageToggleComment = 'wcmt',
		kMessageDuplicateLine = 'wdup',
		kMessageSuggest = 'wsug',
		kMessageCommit = 'wcom',
		kMessageRollback = 'wrol',
		kMessageFind = 'wfnd',
		kMessageFindNext = 'wfnx',
		kMessageFindPrevious = 'wfpr',
		kMessageFilterColumns = 'wfcl',
		kMessageServerStatus = 'wsta',
		kMessageProcesses = 'wprc',
		kMessageUsers = 'wusr',
		kMessageVariables = 'wvar',
		kMessageExport = 'wdex',
		kMessageImport = 'wdim'
	};

	explicit WorkspaceView(const std::shared_ptr<ServerConnection>& connection);

	ServerConnection& Connection() const { return *fConnection; }

	// Called once, when the view is in the window: brings back the SQL tabs, and their results when the app opens the connection
	// again, and reads the schemas
	void Opened(bool withResults = false);

	// The tab of this connection is shown
	void Activated();

	// What would be lost by closing the connection, as a text for the question; empty when nothing would
	std::string UnsavedWork() const;

	// Called before the view goes away: saves the session
	void Closing();

	// Saves the results of all SQL tabs, to show them again the next time
	void SaveResults(bool inBackground);

	// They are also saved this long after the last statement, for the case that the app or the computer stops
	bigtime_t resultsSaveDelay = 120000000;

	// True when the message was a command for this workspace
	bool HandleCommand(BMessage* message);
	void MenusBeginning();

	// ---- SQL tabs ----

	// Null when another kind of tab is shown
	SqlTabView* CurrentTab() const;
	std::vector<SqlTabView*> SqlTabs() const;
	TabPanel* Tabs() const { return fTabs; }

	// An empty tab. Without a schema it starts in the one of the active tab.
	SqlTabView* AddTab(const std::string& sql = "", const std::optional<std::string>& schema = std::nullopt);
	void CloseTab(int index);
	void OpenFiles(const std::vector<entry_ref>& files);

	// ---- Table designer ----

	// Shows the tab of the table, or opens one. Without a name it starts a new table.
	TableDesignerView* OpenDesigner(const std::string& schema, const std::optional<std::string>& table);

	// ---- Administration ----

	// Shows the page, which is open once at most
	AdminPage* OpenAdminPage(AdminPageKind kind);

	NavigatorView* Navigator() const { return fNavigator; }
	SnippetsView* Snippets() const { return fSnippets; }

	// The schemas and the snippets
	TabPanel* SideTabs() const { return fSideTabs; }
	OutputView* Output() const { return fOutput; }
	HistoryView* History() const { return fHistory; }

	// ---- Commands of the navigator's menu ----

	void SetDefaultSchema(const std::string& schema);
	void ShowRows(const std::string& schema, const std::string& table);
	void ShowDefinition(const NavigatorNode& node);
	void CreateSchema();
	void DropObject(const NavigatorNode& node);
	void TruncateTable(const NavigatorNode& node);
	void RefreshNavigator();

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	SqlTabView* AddTabWithState(const SqlTabState& state);
	void SaveSession();
	void ReadResults();
	void MarkSessionChanged();
	void UpdateTabTitle(const WorkspaceDocument* document);
	void TabSelected();
	void ShowNavigatorMenu(const NavigatorNode* node, BPoint screenWhere);

	// Shows statements that change something, runs them when the user agrees, and then calls the function
	void ReviewAndRun(const std::string& title, const std::string& explanation, const std::string& sql,
		const std::string& action, std::function<void()> done);

	const std::shared_ptr<ServerConnection> fConnection;
	std::shared_ptr<TaskQueue> fTasks;
	int fLastTabNumber = 0;

	// When the session last changed; 0 when it is saved
	bigtime_t fSessionChangeTime = 0;
	bool fIsRestoring = false;

	// The same for the results. Nothing is saved while the old ones are being read.
	bigtime_t fResultsChangeTime = 0;
	bool fIsReadingResults = false;
	std::unique_ptr<BMessageRunner> fSaveTimer;
	std::unique_ptr<BFilePanel> fOpenPanel;

	NavigatorView* fNavigator = nullptr;
	SnippetsView* fSnippets;
	TabPanel* fSideTabs;
	TabPanel* fTabs;
	TabPanel* fBottomTabs;
	OutputView* fOutput;
	HistoryView* fHistory;
	BSplitView* fMainSplit;
	BSplitView* fRightSplit;
};

} // namespace spyhop
