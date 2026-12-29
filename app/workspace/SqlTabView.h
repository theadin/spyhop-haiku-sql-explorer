#pragma once

#include <FilePanel.h>
#include <GroupView.h>
#include <MessageRunner.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/grid/ResultGrid.h"
#include "app/workspace/LogViews.h"
#include "app/workspace/ResultView.h"
#include "app/workspace/TabSession.h"
#include "app/workspace/WorkspaceDocument.h"
#include "core/db/EditRunner.h"
#include "core/edit/TransactionState.h"
#include "core/model/StatementResult.h"
#include "core/sql/SqlStatementCheck.h"
#include "core/store/ResultsStore.h"
#include "core/store/SessionStore.h"
#include "core/text/TextFind.h"

class BButton;
class BCheckBox;
class BMenu;
class BMenuField;
class BStatusBar;
class BStringView;

namespace spyhop {

class FindBar;
class ServerConnection;
class SqlEditor;
class TabPanel;
class TaskQueue;

// One SQL tab: the editor, the buttons that run it, and the results below. It has a server session of its own.
class SqlTabView : public BGroupView, public WorkspaceDocument {
public:
	SqlTabView(const std::shared_ptr<ServerConnection>& connection, const SqlTabState& state);
	~SqlTabView() override;

	// ---- What the owner reacts to; set them all before the view is used ----

	std::function<void()> onTitleChanged;

	// The text, the file or the schema changed, so the session has to be saved
	std::function<void()> onChanged;

	// There are other results than before
	std::function<void()> onResultsChanged;

	std::function<void(const OutputView::Entry& entry)> onOutput;
	std::function<void(const QueryHistoryEntry& entry)> onHistory;

	// A statement created, changed or dropped something
	std::function<void()> onStructureChanged;

	std::function<void(const std::vector<entry_ref>& files)> onFilesDropped;

	// ---- State ----

	// The name on the tab, with " *" when the text is not saved in its file
	std::string Title() const override;
	std::string ToolTipText() const override;
	SqlTabState State() const;

	const std::optional<std::string>& Schema() const { return fSchema; }
	void SetSchema(const std::optional<std::string>& schema);

	SqlEditor* Editor() const { return fEditor; }
	TabPanel* Results() const { return fResults; }
	bool IsRunning() const { return fIsRunning; }

	// A script is running or being checked, or the session does something else
	bool IsBusy() const { return fIsRunning || fIsChecking || fIsPerforming; }

	// Rows of the results with edits that are not applied. A new script keeps those of kept results.
	int UnappliedEditCount(bool withKeptResults = true) const;
	const TransactionState& Transaction() const { return fTransaction; }

	// The row limit is a setting that all tabs share, so it can be changed elsewhere
	void UpdateRowLimitLabel();

	// The results that can be shown again the next time. Edits that were not applied are not in them.
	std::vector<SavedResult> ResultsToSave() const;
	void ShowSavedResults(const std::vector<SavedResult>& results);

	// The line about the running statement
	const std::string& Status() const { return fStatusText; }

	// ---- Commands ----

	// The selected text, or the whole script
	void ExecuteAll();

	// The selected text, or the statement the caret is in
	void ExecuteCurrent();
	void Stop();
	void Explain();

	// Shows how the current statement could be faster
	void Tips();

	// Runs SQL without asking. Only for statements of the app that read.
	void RunQuery(const std::string& sql);

	void Save();
	void SaveAs();

	// The function is called later when the user has to choose a file first
	void AskToClose(std::function<void()> close) override;

	// ---- Finding text ----

	// In the result when the user is there, otherwise in the editor
	void Find();
	void FindNext(bool isForward);

	// To the box that finds columns of the result
	void FilterColumns();
	FindBar* EditorFindBar() const { return fFindBar; }

	// ---- Transactions ----

	// Asks first when something waits for COMMIT
	void SetAutoCommit(bool isAutoCommit);
	void Commit();
	void Rollback();

	// Shows the statements that wait for COMMIT
	void ShowPending();

	// Shows the SQL for the edits of a result, and saves them when the user agrees
	void ApplyEdits(ResultView* view);

	// Asks for a file and writes the rows of a result into it
	void ExportResult(ResultView* view, ResultExporter::Format format);

	// The same without asking. It is written on another thread; the output log says how it went.
	void ExportTo(const std::string& path, std::shared_ptr<const ResultExporter::Job> job);

	// Fills the schema menu before a menu opens
	void MenusBeginning();

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	enum class PendingAnswer {
		Cancel,
		Rollback,
		Commit
	};

	ResultView* FocusedResult() const;
	void SearchEditor(size_t from, bool selects);
	void ShowEditorMatches(bool selects);
	void CloseFind();
	SessionSettings Settings() const;
	ScriptListener NoteListener();
	void Perform(const std::string& status, std::function<void(DbSession&)> job,
		std::function<void(const std::optional<SessionFailure>&)> done);
	void EndTransaction(const std::string& statement, bool turnsAutoCommitOn, std::function<void()> then = nullptr);
	PendingAnswer AskAboutPending(const std::string& title, const std::string& reason);
	void ReportTransaction(const std::string& message, bool isError = true);
	void SessionLost();
	void UpdateTransaction();
	void ResolveEditing(ResultView* view, const std::optional<std::string>& schema);
	void EditsApplied(const std::shared_ptr<ResultSet>& result, const EditRunner::Outcome& outcome);
	void ReadAgain(ResultView* view);
	ResultView* FindResult(const std::shared_ptr<ResultSet>& result) const;
	void CheckAndRun(const std::string& sql, size_t start, bool isWholeScript, const std::string& title);
	void Run(std::vector<SqlStatement> statements, std::optional<std::pair<size_t, size_t>> highlight);
	void Start(std::vector<SqlStatement> statements, const SessionSettings& settings);
	void ShowProgress();
	ResultView* MakeResultView(const std::shared_ptr<ResultSet>& rows, const std::string& sql);
	void ShowNewResults();
	void StatementFinished(int index, const StatementResult& result, const StatementEffects& effects);
	void RunFinished(const std::optional<std::string>& schema, const std::optional<std::string>& error);
	void RemoveOldResults();
	void ShowResultMenu(int index, BPoint screenWhere);
	void Record(const StatementResult& result);
	void UpdateButtons();
	void SetStatus(const std::string& text);
	bool WriteFile(const std::string& path);
	void TitleChanged();
	void Changed();

	const std::shared_ptr<ServerConnection> fConnection;
	const std::shared_ptr<TabSession> fSession;

	// Its own, so answers that arrive after the tab was closed are dropped
	std::shared_ptr<TaskQueue> fTasks;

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
	// The session does something other than a script: COMMIT, or saving edits
	bool fIsPerforming = false;
	// The user pressed Stop during it
	bool fWasStopped = false;
	// The result that is being read again after its edits were saved. The new one takes its place.
	std::shared_ptr<ResultSet> fReplacedResult;
	ResultGrid::Place fPlace;
	// The filters and find bars of the results that were removed, for the new ones in the same order
	std::vector<ResultView::Look> fOldLooks;
	TextFind fFind;
	TransactionState fTransaction;
	std::vector<SqlStatement> fStatements;
	int fStatementIndex = 0;
	std::shared_ptr<QueryRunMonitor> fMonitor;
	// The tabs of the running statement
	std::vector<ResultView*> fLiveResults;
	int fResultNumber = 0;
	// How many results the running script has given
	size_t fNewResultCount = 0;
	bool fHasChangedStructure = false;
	bigtime_t fHighlightStart = 0;
	bool fIsHighlighted = false;
	std::unique_ptr<BMessageRunner> fTicker;

	std::unique_ptr<BFilePanel> fSavePanel;
	std::unique_ptr<BFilePanel> fExportPanel;
	std::shared_ptr<const ResultExporter::Job> fExport;
	std::function<void()> fCloseAfterSave;
	std::function<void()> fCloseAfterCommit;
	std::string fStatusText;

	SqlEditor* fEditor;
	FindBar* fFindBar;
	TabPanel* fResults;
	BButton* fExecuteAllButton;
	BButton* fExecuteCurrentButton;
	BButton* fStopButton;
	BButton* fExplainButton;
	BButton* fTipsButton;
	BMenu* fSchemaMenu;
	BMenu* fRowLimitMenu;
	BMenuField* fSchemaField;
	BMenuField* fRowLimitField;
	BCheckBox* fAutoCommitBox;
	BGroupView* fTransactionBar;
	BStringView* fTransactionText;
	BButton* fPendingButton;
	BButton* fRollbackButton;
	BButton* fCommitButton;
	BStringView* fStatus;
	BStatusBar* fProgress;
};

} // namespace spyhop
