#pragma once

#include <FilePanel.h>
#include <GroupView.h>
#include <MessageRunner.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/workspace/LogViews.h"
#include "app/workspace/TabSession.h"
#include "core/model/StatementResult.h"
#include "core/sql/SqlStatementCheck.h"
#include "core/store/SessionStore.h"

class BButton;
class BMenu;
class BMenuField;
class BStatusBar;
class BStringView;

namespace spyhop {

class ResultView;
class ServerConnection;
class SqlEditor;
class TabPanel;
class TaskQueue;

// One SQL tab: the editor, the buttons that run it, and the results below. It has a server session of its own.
class SqlTabView : public BGroupView {
public:
	SqlTabView(const std::shared_ptr<ServerConnection>& connection, const std::shared_ptr<TaskQueue>& tasks,
		const SqlTabState& state);
	~SqlTabView() override;

	// ---- What the owner reacts to; set them all before the view is used ----

	std::function<void()> onTitleChanged;

	// The text, the file or the schema changed, so the session has to be saved
	std::function<void()> onChanged;

	std::function<void(const OutputView::Entry& entry)> onOutput;
	std::function<void(const QueryHistoryEntry& entry)> onHistory;

	// A statement created, changed or dropped something
	std::function<void()> onStructureChanged;

	std::function<void(const std::vector<entry_ref>& files)> onFilesDropped;

	// ---- State ----

	// The name on the tab, with " *" when the text is not saved in its file
	std::string Title() const;
	std::string ToolTipText() const;
	SqlTabState State() const;

	const std::optional<std::string>& Schema() const { return fSchema; }
	void SetSchema(const std::optional<std::string>& schema);

	SqlEditor* Editor() const { return fEditor; }
	TabPanel* Results() const { return fResults; }
	bool IsRunning() const { return fIsRunning; }

	// The line about the running statement
	const std::string& Status() const { return fStatusText; }

	// ---- Commands ----

	// The selected text, or the whole script
	void ExecuteAll();

	// The selected text, or the statement the caret is in
	void ExecuteCurrent();
	void Stop();
	void Explain();

	// Runs SQL without asking. Only for statements of the app that read.
	void RunQuery(const std::string& sql);

	void Save();
	void SaveAs();

	// Asks what to do with text that is not saved. The function is called when the tab can be closed, which is later when
	// the user has to choose a file first.
	void AskToClose(std::function<void()> close);

	// Fills the schema menu before a menu opens
	void MenusBeginning();

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	void CheckAndRun(const std::string& sql, size_t start, bool isWholeScript, const std::string& title);
	void Run(std::vector<SqlStatement> statements, std::optional<std::pair<size_t, size_t>> highlight);
	void ShowProgress();
	void ShowNewResults();
	void StatementFinished(int index, const StatementResult& result);
	void RunFinished(const std::optional<std::string>& schema, const std::optional<std::string>& error);
	void RemoveOldResults();
	void ShowResultMenu(int index, BPoint screenWhere);
	void Record(const StatementResult& result);
	void UpdateButtons();
	void UpdateRowLimitLabel();
	void SetStatus(const std::string& text);
	bool WriteFile(const std::string& path);
	void TitleChanged();
	void Changed();

	const std::shared_ptr<ServerConnection> fConnection;
	const std::shared_ptr<TaskQueue> fTasks;
	const std::shared_ptr<TabSession> fSession;

	// The tab's own name, shown while it has no file
	std::string fBaseTitle;
	std::optional<std::string> fFilePath;
	std::optional<std::string> fSchema;
	bool fIsModified = false;

	// ---- The running script ----

	bool fIsRunning = false;
	// The primary keys are being looked up before a script with UPDATE or DELETE runs
	bool fIsChecking = false;
	bool fIsStopping = false;
	std::vector<SqlStatement> fStatements;
	int fStatementIndex = 0;
	std::shared_ptr<QueryRunMonitor> fMonitor;
	// The tabs of the running statement
	std::vector<ResultView*> fLiveResults;
	int fResultNumber = 0;
	bool fHasChangedStructure = false;
	bigtime_t fHighlightStart = 0;
	bool fIsHighlighted = false;
	std::unique_ptr<BMessageRunner> fTicker;

	std::unique_ptr<BFilePanel> fSavePanel;
	std::function<void()> fCloseAfterSave;
	std::string fStatusText;

	SqlEditor* fEditor;
	TabPanel* fResults;
	BButton* fExecuteAllButton;
	BButton* fExecuteCurrentButton;
	BButton* fStopButton;
	BButton* fExplainButton;
	BMenu* fSchemaMenu;
	BMenu* fRowLimitMenu;
	BMenuField* fSchemaField;
	BMenuField* fRowLimitField;
	BStringView* fStatus;
	BStatusBar* fProgress;
};

} // namespace spyhop
