#include "app/workspace/SqlTabView.h"

#include <Button.h>
#include <CheckBox.h>
#include <Entry.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <NodeInfo.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <SplitView.h>
#include <StatusBar.h>
#include <StringView.h>

#include <algorithm>
#include <cstdio>
#include <ctime>

#include "app/AppServices.h"
#include "app/MainWindow.h"
#include "app/connection/ServerConnection.h"
#include "app/editor/SqlEditor.h"
#include "app/grid/ResultGrid.h"
#include "app/support/ClipboardText.h"
#include "app/support/Colours.h"
#include "app/support/FindBar.h"
#include "app/support/Question.h"
#include "app/support/TabPanel.h"
#include "app/support/TextPrompt.h"
#include "app/support/ViewTools.h"
#include "app/tips/TipsWindow.h"
#include "app/workspace/ResultView.h"
#include "app/workspace/SqlTextWindow.h"
#include "core/db/DbError.h"
#include "core/db/QueryProgressText.h"
#include "core/edit/ResultEdits.h"
#include "core/preferences/PreferencesForm.h"
#include "core/sql/DataChangeStatement.h"
#include "core/store/TextFile.h"
#include "core/text/Ascii.h"
#include "core/text/NumberText.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageAll = 'sall';
constexpr uint32 kMessageCurrent = 'scur';
constexpr uint32 kMessageStop = 'sstp';
constexpr uint32 kMessageExplain = 'sexp';
constexpr uint32 kMessageTips = 'stip';
constexpr uint32 kMessageExportTo = 'sxto';
constexpr uint32 kMessageTick = 'stck';
constexpr uint32 kMessageSchema = 'ssch';
constexpr uint32 kMessageRowLimit = 'slim';
constexpr uint32 kMessageSaveRequested = 'ssav';
constexpr uint32 kMessageAutoCommit = 'sacm';
constexpr uint32 kMessageCommit = 'scmt';
constexpr uint32 kMessageRollback = 'srbk';
constexpr uint32 kMessagePending = 'spnd';
constexpr uint32 kMessageCloseNow = 'scls';

// How often the screen follows a running statement, in microseconds
constexpr bigtime_t kTickInterval = 150000;

// The mark on the running statement stays at least this long, so it can be seen
constexpr bigtime_t kMinHighlightTime = 1000000;

// How many statements a question lists
constexpr size_t kMaxListedStatements = 5;


// One line for each statement, with the reason behind it
std::string
ListStatements(const std::vector<std::pair<std::string, std::string>>& statements)
{
	std::string list;
	for (size_t i = 0; i < std::min(statements.size(), kMaxListedStatements); i++) {
		list += (i > 0 ? "\n" : "") + std::string("  • ") + OneLine(statements[i].first, 70);
		if (!statements[i].second.empty())
			list += " - " + statements[i].second;
	}
	if (statements.size() > kMaxListedStatements)
		list += "\n  … and " + std::to_string(statements.size() - kMaxListedStatements) + " more";
	return list;
}


std::string
FileNameOf(const std::string& path)
{
	return path.substr(path.rfind('/') + 1);
}


// "14:02:17", in the time zone of the user
std::string
LocalTimeText(std::chrono::system_clock::time_point time)
{
	const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
	std::tm local{};
	localtime_r(&seconds, &local);
	char text[16];
	std::strftime(text, sizeof(text), "%H:%M:%S", &local);
	return text;
}

} // namespace


SqlTabView::SqlTabView(const std::shared_ptr<ServerConnection>& connection, const SqlTabState& state)
	:
	BGroupView("sql tab", B_VERTICAL, 0),
	fConnection(connection),
	fSession(TabSession::Create(connection)),
	fBaseTitle(state.title),
	fFilePath(state.filePath),
	fSchema(state.schema),
	fIsModified(state.isModified),
	fTransaction(!AppServices::Get().settings.startTabsInManualCommit),
	fEditor(new SqlEditor("editor")),
	fFindBar(new FindBar()),
	fResults(new TabPanel("results"))
{
	// The buttons and menus above the editor
	fExecuteAllButton = new BButton("all", "Execute all", new BMessage(kMessageAll));
	fExecuteCurrentButton = new BButton("current", "Execute current", new BMessage(kMessageCurrent));
	fStopButton = new BButton("stop", "Stop", new BMessage(kMessageStop));
	fExplainButton = new BButton("explain", "Explain", new BMessage(kMessageExplain));
	fTipsButton = new BButton("tips", "Tips", new BMessage(kMessageTips));
	fTipsButton->SetToolTip("Looks for ways to make the current statement faster. The statement is not run.");
	fExecuteAllButton->SetToolTip("Runs the selected text, or the whole script");
	fExecuteCurrentButton->SetToolTip("Runs the selected text, or the statement the caret is in");
	fExplainButton->SetToolTip("Shows how the server would run the current statement");
	fSchemaMenu = new BPopUpMenu("schema", false, false);
	fRowLimitMenu = new BPopUpMenu("row limit", false, false);
	fSchemaField = new BMenuField("schema field", "Schema:", fSchemaMenu);
	fRowLimitField = new BMenuField("row limit field", "Rows:", fRowLimitMenu);
	fRowLimitField->SetToolTip("The most rows that are read for a statement without a LIMIT of its own");

	fAutoCommitBox = new BCheckBox("auto-commit", "Auto-commit", new BMessage(kMessageAutoCommit));
	fAutoCommitBox->SetToolTip("On: every statement is saved at once. Off: changes wait until you press Commit.");

	// The line about the transaction, which is only there while one can be open
	fTransactionBar = new BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING);
	fTransactionText = new BStringView("transaction", "");
	fPendingButton = new BButton("pending", "Show statements…", new BMessage(kMessagePending));
	fRollbackButton = new BButton("rollback", "Roll back", new BMessage(kMessageRollback));
	fCommitButton = new BButton("commit", "Commit", new BMessage(kMessageCommit));
	fRollbackButton->SetToolTip("Undoes everything since the last commit");
	fCommitButton->SetToolTip("Saves everything since the last commit");
	BLayoutBuilder::Group<>(fTransactionBar)
		.SetInsets(B_USE_SMALL_SPACING, 0, B_USE_SMALL_SPACING, 4)
		.Add(fTransactionText)
		.Add(fPendingButton)
		.AddGlue()
		.Add(fRollbackButton)
		.Add(fCommitButton);

	// The line about the running statement
	fStatus = new BStringView("status", "");
	fStatus->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fStatus->SetTruncation(B_TRUNCATE_END);
	fProgress = new BStatusBar("progress");
	fProgress->SetBarHeight(8);
	fProgress->SetExplicitMinSize(BSize(140, B_SIZE_UNSET));
	fProgress->SetExplicitMaxSize(BSize(140, B_SIZE_UNSET));

	BSplitView* split = new BSplitView(B_VERTICAL, 5);
	fEditor->SetExplicitMinSize(BSize(100, 60));
	fResults->SetExplicitMinSize(BSize(100, 60));
	BGroupView* editorGroup = new BGroupView(B_VERTICAL, 0);
	editorGroup->AddChild(fFindBar);
	editorGroup->AddChild(fEditor);
	split->AddChild(editorGroup, 2);
	split->AddChild(fResults, 3);
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.SetInsets(B_USE_SMALL_SPACING, 4, B_USE_SMALL_SPACING, 4)
			.Add(fExecuteAllButton)
			.Add(fExecuteCurrentButton)
			.Add(fStopButton)
			.Add(fExplainButton)
			.Add(fTipsButton)
			.Add(fAutoCommitBox)
			.AddGlue()
			.Add(fSchemaField)
			.Add(fRowLimitField)
		.End()
		.Add(fTransactionBar)
		.Add(split)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.SetInsets(B_USE_SMALL_SPACING, 2, B_USE_SMALL_SPACING, 2)
			.Add(fStatus)
			.Add(fProgress)
		.End();
	fProgress->Hide();
	fTransactionBar->Hide();
	fFindBar->Hide();

	// The editor
	fEditor->SetFontSize(AppServices::Get().settings.editorFontSize);
	fEditor->SetSql(state.text);
	fEditor->SetCompletionSource(
		std::make_unique<SqlCompletionSource>(fConnection->Completion(), [this] { return fSchema; }));
	fEditor->onModified = [this] {
		if (!fIsModified) {
			fIsModified = true;
			TitleChanged();
		}
		Changed();

		// What was found has moved
		if (!fFindBar->IsHidden(fFindBar))
			SearchEditor(fEditor->Caret(), false);
	};
	fFindBar->onTextChanged = [this](const std::string& text) {
		fFind.SetText(text);
		SearchEditor(fEditor->SelectionStart(), true);
	};
	fFindBar->onOptionsChanged = [this](const TextSearch::Options& options) {
		fFind.SetOptions(options);
		SearchEditor(fEditor->SelectionStart(), true);
	};
	fFindBar->onStep = [this](bool isForward) { FindNext(isForward); };
	fFindBar->onClose = [this] { CloseFind(); };
	fEditor->onFilesDropped = [this](const std::vector<entry_ref>& files) {
		if (onFilesDropped)
			onFilesDropped(files);
	};

	// The result tabs
	fResults->onCloseRequested = [this](int index) {
		if (IsBusy())
			return;
		const int editCount = dynamic_cast<ResultView*>(fResults->ContentAt(index))->PendingCount();
		if (editCount == 0 || Question::Confirm("Close Result", NumberText::WithThousands(editCount)
				+ " row(s) of this result have changes that were not applied. Close it and lose them?", "Close")) {
			fResults->RemoveTab(index);
			if (onResultsChanged)
				onResultsChanged();
		}
	};
	fResults->onContextMenu = [this](int index, BPoint screenWhere) {
		if (index >= 0)
			ShowResultMenu(index, screenWhere);
	};

	if (fSchema)
		fConnection->Completion().RequestSchema(*fSchema);
	SetSchema(fSchema);
	UpdateRowLimitLabel();
	UpdateTransaction();
	UpdateButtons();
}


SqlTabView::~SqlTabView()
{
	fSession->Close();
}


void
SqlTabView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	if (fTasks == nullptr)
		fTasks = std::make_shared<TaskQueue>(BMessenger(this));
	for (BButton* button : { fExecuteAllButton, fExecuteCurrentButton, fStopButton, fExplainButton, fTipsButton,
			fPendingButton, fRollbackButton, fCommitButton }) {
		button->SetTarget(this);
	}
	fAutoCommitBox->SetTarget(this);
}


void
SqlTabView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case TaskQueue::kMessageRunTasks:
			fTasks->RunAll();
			break;

		case kMessageAutoCommit:
			SetAutoCommit(fAutoCommitBox->Value() == B_CONTROL_ON);
			break;
		case kMessageCommit:
			Commit();
			break;
		case kMessageRollback:
			Rollback();
			break;
		case kMessagePending:
			ShowPending();
			break;
		case kMessageCloseNow: {
			// This deletes the tab
			const std::function<void()> close = std::move(fCloseAfterCommit);
			if (close)
				close();
			break;
		}

		case kMessageAll:
			ExecuteAll();
			break;
		case kMessageCurrent:
			ExecuteCurrent();
			break;
		case kMessageStop:
			Stop();
			break;
		case kMessageExplain:
			Explain();
			break;
		case kMessageTips:
			Tips();
			break;

		case kMessageTick:
			if (fIsRunning)
				ShowProgress();
			if (!fIsRunning && fIsHighlighted && system_time() - fHighlightStart >= kMinHighlightTime) {
				fEditor->ClearHighlight();
				fIsHighlighted = false;
			}
			if (!fIsRunning && !fIsHighlighted)
				fTicker.reset();
			break;

		case kMessageSchema: {
			const char* schema = nullptr;
			if (message->FindString("schema", &schema) == B_OK)
				SetSchema(std::string(schema));
			break;
		}

		case kMessageRowLimit: {
			int32 limit = 0;
			if (message->FindInt32("limit", &limit) == B_OK) {
				AppServices::Get().settings.rowLimit = limit;
				AppServices::Get().settingsStore.Save(AppServices::Get().settings);
				Window()->PostMessage(MainWindow::kMessageSettingsChanged);
			}
			break;
		}

		case kMessageSaveRequested: {
			entry_ref directory;
			const char* name = nullptr;
			if (message->FindRef("directory", &directory) != B_OK || message->FindString("name", &name) != B_OK)
				break;
			BPath path(&directory);
			path.Append(name);
			const std::function<void()> close = std::move(fCloseAfterSave);
			fCloseAfterSave = nullptr;
			if (WriteFile(path.Path()) && close)
				close();
			break;
		}

		case kMessageExportTo: {
			entry_ref directory;
			const char* name = nullptr;
			if (fExport == nullptr || message->FindRef("directory", &directory) != B_OK
				|| message->FindString("name", &name) != B_OK) {
				break;
			}
			BPath path(&directory);
			path.Append(name);
			ExportTo(path.Path(), std::exchange(fExport, nullptr));
			break;
		}

		case B_CANCEL:
			// The file panel was closed, with or without a choice. A choice was already handled above.
			fCloseAfterSave = nullptr;
			break;

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
SqlTabView::MenusBeginning()
{
	// The schemas can change at any time, and the row limit is shared by all tabs
	fSchemaMenu->RemoveItems(0, fSchemaMenu->CountItems(), true);
	for (const std::string& schema : fConnection->Completion().SchemaNames()) {
		BMessage* message = new BMessage(kMessageSchema);
		message->AddString("schema", schema.c_str());
		BMenuItem* item = new BMenuItem(schema.c_str(), message);
		item->SetMarked(fSchema && Ascii::EqualsIgnoreCase(schema, *fSchema));
		item->SetEnabled(!IsBusy());
		fSchemaMenu->AddItem(item);
	}
	fSchemaMenu->SetTargetForItems(this);

	fRowLimitMenu->RemoveItems(0, fRowLimitMenu->CountItems(), true);
	for (const int limit : RowLimit::Choices(AppServices::Get().settings.rowLimit)) {
		BMessage* message = new BMessage(kMessageRowLimit);
		message->AddInt32("limit", limit);
		BMenuItem* item
			= new BMenuItem(limit == 0 ? "No limit" : NumberText::WithThousands(limit).c_str(), message);
		item->SetMarked(limit == AppServices::Get().settings.rowLimit);
		fRowLimitMenu->AddItem(item);
	}
	fRowLimitMenu->SetTargetForItems(this);
}


void
SqlTabView::UpdateRowLimitLabel()
{
	const int limit = AppServices::Get().settings.rowLimit;
	fRowLimitField->MenuItem()->SetLabel(limit == 0 ? "No limit" : NumberText::WithThousands(limit).c_str());
}


// #pragma mark - State


std::string
SqlTabView::Title() const
{
	if (!fFilePath)
		return fBaseTitle;
	return FileNameOf(*fFilePath) + (fIsModified ? " *" : "");
}


std::string
SqlTabView::ToolTipText() const
{
	return fFilePath.value_or("");
}


SqlTabState
SqlTabView::State() const
{
	return { fBaseTitle, fEditor->Text(), fFilePath, fSchema, fIsModified };
}


void
SqlTabView::SetSchema(const std::optional<std::string>& schema)
{
	const bool isChanged = schema != fSchema;
	fSchema = schema;
	fSchemaField->MenuItem()->SetLabel(schema ? schema->c_str() : "none");
	if (schema)
		fConnection->Completion().RequestSchema(*schema);
	if (isChanged) {
		Changed();
		if (onTitleChanged)
			onTitleChanged();
	}
}


void
SqlTabView::TitleChanged()
{
	if (onTitleChanged)
		onTitleChanged();
}


void
SqlTabView::Changed()
{
	if (onChanged)
		onChanged();
}


// #pragma mark - Running


void
SqlTabView::ExecuteAll()
{
	const std::string text = fEditor->Text();
	const size_t start = fEditor->SelectionStart();
	const size_t end = fEditor->SelectionEnd();
	const std::string selected = text.substr(start, end - start);
	if (Ascii::Trim(selected).empty())
		CheckAndRun(text, std::string::npos, true, "Execute All");
	else
		CheckAndRun(selected, std::string::npos, true, "Execute All");
}


void
SqlTabView::ExecuteCurrent()
{
	const std::optional<SqlRunTarget> target = SqlRunTarget::Find(fEditor->Text(), fEditor->Caret(),
		fEditor->SelectionStart(), fEditor->SelectionEnd());
	if (target)
		CheckAndRun(target->sql, target->start, false, "Execute Current");
}


void
SqlTabView::Explain()
{
	const std::optional<SqlRunTarget> target = SqlRunTarget::Find(fEditor->Text(), fEditor->Caret(),
		fEditor->SelectionStart(), fEditor->SelectionEnd());
	if (!target || IsBusy())
		return;
	if (!SqlStatementCheck::CanExplain(target->sql)) {
		Question::Inform("Explain", "EXPLAIN works with SELECT, INSERT, UPDATE, DELETE, REPLACE and WITH statements.");
		return;
	}

	// Only the first statement gets the EXPLAIN; a second one in the text would really run
	if (!SqlStatementCheck::IsSingleStatement(target->sql)) {
		Question::Inform("Explain", "EXPLAIN works on one statement at a time. Select a single statement, or put the caret in "
			"it. A /*! ... */ comment inside the statement is not allowed.");
		return;
	}
	RunQuery("EXPLAIN " + target->sql);
}


void
SqlTabView::Tips()
{
	const std::optional<SqlRunTarget> target = SqlRunTarget::Find(fEditor->Text(), fEditor->Caret(),
		fEditor->SelectionStart(), fEditor->SelectionEnd());
	if (!target || IsBusy())
		return;
	if (const std::optional<std::string> reason = QueryTipAdvisor::CheckSupported(target->sql)) {
		Question::Inform("Tips", *reason);
		return;
	}

	// The session is asked for its schema, because a USE may have changed it
	const auto tips = std::make_shared<std::vector<QueryTip>>();
	Perform("Looking for tips…",
		[tips, sql = target->sql](DbSession& session) {
			MetadataService metadata(session);
			*tips = QueryTipAdvisor::Analyze(sql, session.CurrentSchema(),
				[&](const std::string& schema, const std::string& table) { return metadata.GetTuningInfo(schema, table); },
				[&](const std::string& explainSql) { return ExplainPlan::FromTable(session.Query(explainSql)); });
		},
		[this, tips, sql = target->sql](const std::optional<SessionFailure>& failure) {
			if (fWasStopped)
				return;
			if (failure)
				Question::Warn("Tips", failure->message);
			else
				(new TipsWindow(Window(), sql, *tips))->Show();
		});
}


void
SqlTabView::RunQuery(const std::string& sql)
{
	if (!IsBusy())
		Run(SqlStatementSplitter::Split(sql), std::nullopt);
}


// Asks before statements that can do damage: UPDATE and DELETE without a WHERE that uses the primary key, and for a whole
// script also everything else that is not a SELECT. A single statement the user picked is a deliberate choice.
void
SqlTabView::CheckAndRun(const std::string& sql, size_t start, bool isWholeScript, const std::string& title)
{
	const std::vector<SqlStatement> statements = SqlStatementSplitter::Split(sql);
	if (IsBusy() || statements.empty())
		return;
	std::optional<std::pair<size_t, size_t>> highlight;
	if (start != std::string::npos)
		highlight = { start, sql.size() };

	const auto askAndRun = [this, statements, isWholeScript, title, highlight](const std::vector<RiskyStatement>& risky) {
		// The risky statements, and then the others that are not a SELECT
		std::vector<std::pair<std::string, std::string>> riskyItems;
		for (const RiskyStatement& item : risky)
			riskyItems.emplace_back(item.statement.text, item.reason);
		std::vector<std::pair<std::string, std::string>> otherItems;
		if (isWholeScript) {
			for (const SqlStatement& statement : SqlStatementCheck::FindNonSelect(statements)) {
				if (std::none_of(risky.begin(), risky.end(),
						[&](const RiskyStatement& item) { return item.statement.start == statement.start; })) {
					otherItems.emplace_back(statement.text, "");
				}
			}
		}

		std::string text;
		if (!riskyItems.empty())
			text = "These statements may change more rows than intended:\n\n" + ListStatements(riskyItems) + "\n\n";
		if (!otherItems.empty()) {
			text += std::string("The script ") + (riskyItems.empty() ? "contains " : "also contains ")
				+ std::to_string(otherItems.size())
				+ " statement(s) that are not SELECT and may change data or structure:\n\n" + ListStatements(otherItems)
				+ "\n\n";
		}
		if (text.empty() || Question::Confirm(title, text + "Execute anyway?", "Execute"))
			Run(statements, highlight);
	};

	// The primary keys are only needed for UPDATE and DELETE
	if (std::none_of(statements.begin(), statements.end(),
			[](const SqlStatement& statement) { return ParseDataChange(statement.text).has_value(); })) {
		askAndRun({});
		return;
	}
	fIsChecking = true;
	SetStatus("Checking the statements…");
	UpdateButtons();
	fConnection->Ask<std::vector<RiskyStatement>>(fTasks,
		[statements, schema = fSchema](MetadataService& metadata) {
			return FindRiskyChanges(statements, schema, [&](const std::string& schema, const std::string& table) {
				return metadata.GetPrimaryKeyColumns(schema, table);
			});
		},
		[this, askAndRun](std::vector<RiskyStatement> risky) {
			fIsChecking = false;
			SetStatus("");
			UpdateButtons();
			askAndRun(risky);
		},
		[](const std::string&) {
			// Cannot happen: a lookup that fails only means that there is no warning
		});
}


void
SqlTabView::Run(std::vector<SqlStatement> statements, std::optional<std::pair<size_t, size_t>> highlight)
{
	if (statements.empty())
		return;

	// The results of the last script go away, and with them the edits in them
	const int editCount = UnappliedEditCount(false);
	if (editCount > 0 && !Question::Confirm("Execute", NumberText::WithThousands(editCount) + " row(s) in the results have "
			"changes that were not applied. Run the statements and lose these changes?", "Execute")) {
		return;
	}
	RemoveOldResults();
	if (highlight) {
		fEditor->Highlight(highlight->first, highlight->second);
		fHighlightStart = system_time();
		fIsHighlighted = true;
	}
	fReplacedResult = nullptr;
	Start(std::move(statements), Settings());
}


void
SqlTabView::Start(std::vector<SqlStatement> statements, const SessionSettings& settings)
{
	fIsRunning = true;
	fIsStopping = false;
	fHasChangedStructure = false;
	fMonitor = nullptr;
	fLiveResults.clear();
	fStatements = statements;
	fStatementIndex = 0;
	fNewResultCount = 0;
	// An open session is tested first, because it can have died without a sign
	SetStatus(fSession->IsOpen() ? "Checking the connection…" : "Connecting…");
	UpdateButtons();
	const BMessage tick(kMessageTick);
	fTicker = std::make_unique<BMessageRunner>(BMessenger(this), &tick, kTickInterval);

	ScriptListener listener = NoteListener();
	listener.onStatementStarted = [this](int index, const std::shared_ptr<QueryRunMonitor>& monitor) {
		fStatementIndex = index;
		fMonitor = monitor;
		fLiveResults.clear();
		ShowProgress();
	};
	listener.onStatementFinished = [this](int index, const std::shared_ptr<StatementResult>& result,
			const StatementEffects& effects) { StatementFinished(index, *result, effects); };
	listener.onFinished = [this](const std::optional<std::string>& schema, const std::optional<std::string>& error) {
		RunFinished(schema, error);
	};
	fSession->Run(fTasks, std::move(statements), settings, AppServices::Get().settings.rowLimit, std::move(listener));
}


void
SqlTabView::Stop()
{
	if ((!fIsRunning && !fIsPerforming) || fIsStopping)
		return;
	fIsStopping = true;
	SetStatus("Stopping…");
	UpdateButtons();
	fSession->Stop();
}


void
SqlTabView::ShowProgress()
{
	ShowNewResults();
	if (fMonitor == nullptr || fIsStopping)
		return;
	const QueryProgress progress = QueryProgressText::Format(fMonitor->Snapshot(), fStatementIndex + 1,
		static_cast<int>(fStatements.size()));
	SetStatus(progress.text);

	// The bar needs a known total
	if (progress.percent) {
		if (fProgress->IsHidden(fProgress))
			fProgress->Show();
		fProgress->SetTo(static_cast<float>(*progress.percent));
	} else if (!fProgress->IsHidden(fProgress)) {
		fProgress->Hide();
	}
}


ResultView*
SqlTabView::MakeResultView(const std::shared_ptr<ResultSet>& rows, const std::string& sql)
{
	ResultView* view = new ResultView(rows, sql);
	view->onApply = [this, view] { ApplyEdits(view); };
	view->onExport = [this, view](ResultExporter::Format format) { ExportResult(view, format); };
	return view;
}


std::vector<SavedResult>
SqlTabView::ResultsToSave() const
{
	std::vector<SavedResult> results;
	for (int i = 0; i < fResults->CountTabs(); i++) {
		const ResultView* view = dynamic_cast<ResultView*>(fResults->ContentAt(i));
		if (!view->IsFinished() || !ResultsStore::CanSave(*view->Result()))
			continue;
		SavedResult result;
		result.title = fResults->LabelAt(i);
		result.sql = view->Sql();
		result.schema = view->schema;
		result.isKept = view->isKept;
		result.isSelected = i == fResults->Selection();
		result.readTime = view->ReadTime();
		result.rows = view->Result();
		results.push_back(std::move(result));
	}
	return results;
}


void
SqlTabView::ShowSavedResults(const std::vector<SavedResult>& results)
{
	// The user was faster and has run something
	if (IsBusy() || fResults->CountTabs() > 0)
		return;
	int selected = 0;
	for (const SavedResult& result : results) {
		ResultView* view = MakeResultView(result.rows, result.sql);
		view->isKept = result.isKept;
		view->schema = result.schema;
		if (result.isSelected)
			selected = fResults->CountTabs();
		fResults->AddTab(view, result.title);
		fResults->SetTabToolTip(fResults->CountTabs() - 1, OneLine(view->Sql(), 400));
		view->SetRestored(result.readTime);
	}
	fResultNumber = fResults->CountTabs();
	fResults->Select(selected);
}


void
SqlTabView::ShowNewResults()
{
	if (fMonitor == nullptr)
		return;

	// A tab for each result that started to arrive
	const std::vector<std::shared_ptr<ResultSet>> resultSets = fMonitor->StartedResultSets();
	for (size_t i = fLiveResults.size(); i < resultSets.size(); i++) {
		ResultView* view = MakeResultView(resultSets[i], fStatements[fStatementIndex].text);
		const size_t number = fNewResultCount++;
		fLiveResults.push_back(view);

		// Rows that are read again take the place of the old ones
		int index = fResults->CountTabs();
		if (ResultView* old = FindResult(fReplacedResult)) {
			index = fResults->IndexOf(old);
			const std::string label = fResults->LabelAt(index);
			view->isKept = old->isKept;
			fPlace = old->Grid()->CurrentPlace();
			view->SetLook(old->CurrentLook());
			fResults->RemoveTab(index);
			fResults->InsertTab(index, view, label);
		} else {
			fResults->AddTab(view, "Result " + std::to_string(++fResultNumber));

			// Running a script again keeps the filter and the find bar
			if (number < fOldLooks.size())
				view->SetLook(fOldLooks[number]);
		}
		fResults->SetTabToolTip(index, OneLine(view->Sql(), 400));
		fResults->Select(index);
	}

	// Only the last one can still grow
	if (!fLiveResults.empty())
		fLiveResults.back()->Update();
}


void
SqlTabView::StatementFinished(int index, const StatementResult& result, const StatementEffects& effects)
{
	fStatementIndex = index;
	ShowNewResults();
	for (ResultView* view : fLiveResults) {
		view->Finish(result);
		if (!result.Succeeded())
			view->SetPlan(EditableResult::ReadOnly("the statement ended before all rows had arrived"));
		else if (fLiveResults.size() > 1)
			view->SetPlan(EditableResult::ReadOnly("the statement returned several results"));
		else
			ResolveEditing(view, effects.schema);
	}
	if (fReplacedResult != nullptr && !fLiveResults.empty())
		fLiveResults.front()->Grid()->ReturnTo(fPlace);
	fLiveResults.clear();
	fMonitor = nullptr;
	Record(result);

	// What the statement did to the transaction
	if (!result.Succeeded() && DbError("", result.errorNumber).IsConnectionLost()) {
		SessionLost();
	} else {
		const TransactionState::Note note = result.Succeeded()
			? fTransaction.StatementSucceeded(result.sql, result.rowsAffected) : fTransaction.StatementFailed(result.errorNumber);
		if (effects.isAutoCommit)
			fTransaction.SetAutoCommit(*effects.isAutoCommit);
		if (note == TransactionState::Note::ImplicitlyCommitted) {
			ReportTransaction("This kind of statement always commits, so the changes that were waiting are saved now too.",
				false);
		} else if (note == TransactionState::Note::RolledBackByDeadlock) {
			ReportTransaction("Because of the deadlock, the server has undone the whole transaction.");
		}
		UpdateTransaction();
	}
	if (result.Succeeded() && SqlStatementCheck::ChangesStructure(result.sql))
		fHasChangedStructure = true;
}


void
SqlTabView::Record(const StatementResult& result)
{
	// The Output tab says what happened
	std::string message;
	char times[80] = "";
	if (result.wasCancelled) {
		message = "Stopped.";
		if (!result.resultSets.empty())
			message += " " + NumberText::WithThousands(result.resultSets.back()->RowCount()) + " row(s) had arrived.";
	} else if (!result.Succeeded()) {
		message = (result.errorNumber != 0 ? "Error " + std::to_string(result.errorNumber) + ": " : "")
			+ *result.errorMessage;
	} else if (result.resultSets.size() == 1) {
		message = NumberText::WithThousands(result.resultSets[0]->RowCount()) + " row(s) returned"
			+ (result.resultSets[0]->IsTruncated() ? " (row limit reached)" : "");
		if (const std::optional<Seconds> fetchTime = result.FetchTime()) {
			std::snprintf(times, sizeof(times), ", query %.3f s, fetch %.3f s", result.executeTime->count(),
				fetchTime->count());
			message += times;
		}
	} else if (result.resultSets.size() > 1) {
		message = std::to_string(result.resultSets.size()) + " results returned";
	} else {
		message = NumberText::WithThousands(std::max<int64_t>(result.rowsAffected, 0)) + " row(s) affected";
		if (result.lastInsertId != 0)
			message += ", last insert id " + std::to_string(result.lastInsertId);
	}
	onOutput({ result.sql, message, result.duration, !result.Succeeded() });
	if (!result.Succeeded())
		SetStatus(message);

	// Reading the rows again was not the user's statement
	if (fReplacedResult != nullptr)
		return;
	QueryHistoryEntry entry;
	entry.time = std::chrono::time_point_cast<UtcTime::TimePoint::duration>(std::chrono::system_clock::now());
	entry.sql = result.sql;
	entry.schema = fSchema;
	entry.succeeded = result.Succeeded();
	entry.durationMs = static_cast<int64_t>(result.duration.count() * 1000);
	onHistory(entry);
}


void
SqlTabView::RunFinished(const std::optional<std::string>& schema, const std::optional<std::string>& error)
{
	// The status keeps the error of a statement that failed
	const bool wasStopped = fIsStopping;
	fIsRunning = false;
	fIsStopping = false;
	fMonitor = nullptr;
	if (error) {
		onOutput({ "Connect", *error, std::nullopt, true });
		SetStatus(*error);
	} else if (wasStopped) {
		SetStatus("Stopped.");
	} else if (fStatusText.starts_with("Error ") == false) {
		SetStatus("");
	}
	if (!fProgress->IsHidden(fProgress))
		fProgress->Hide();

	// A USE in the script changed the schema of the tab. Rows that were read again are from the schema they had before.
	if (schema && fReplacedResult == nullptr)
		SetSchema(schema);
	fReplacedResult = nullptr;
	UpdateButtons();
	if (onResultsChanged)
		onResultsChanged();
	if (fHasChangedStructure && onStructureChanged)
		onStructureChanged();
}


void
SqlTabView::RemoveOldResults()
{
	fOldLooks.clear();
	for (int i = fResults->CountTabs() - 1; i >= 0; i--) {
		const ResultView* view = dynamic_cast<ResultView*>(fResults->ContentAt(i));
		if (!view->isKept) {
			fOldLooks.insert(fOldLooks.begin(), view->CurrentLook());
			fResults->RemoveTab(i);
		}
	}
	if (fResults->CountTabs() == 0)
		fResultNumber = 0;
}


void
SqlTabView::ShowResultMenu(int index, BPoint screenWhere)
{
	ResultView* view = dynamic_cast<ResultView*>(fResults->ContentAt(index));
	BPopUpMenu menu("result", false, false);
	BMenuItem* keep = new BMenuItem("Keep this result", nullptr);
	keep->SetMarked(view->isKept);
	BMenuItem* copySql = new BMenuItem("Copy its statement", nullptr);
	BMenuItem* close = new BMenuItem("Close", nullptr);
	close->SetEnabled(!IsBusy());
	menu.AddItem(keep);
	menu.AddItem(copySql);
	menu.AddSeparatorItem();
	menu.AddItem(close);

	const BMenuItem* chosen = menu.Go(screenWhere);
	if (chosen == keep) {
		// A kept tab is marked in its name
		view->isKept = !view->isKept;
		const std::string label = fResults->LabelAt(index);
		fResults->SetLabel(index, view->isKept ? label + " (kept)" : label.substr(0, label.find(" (kept)")));
	} else if (chosen == copySql) {
		CopyToClipboard(view->Sql());
	} else if (chosen == close) {
		fResults->onCloseRequested(index);
	}
}


// #pragma mark - Export


void
SqlTabView::ExportResult(ResultView* view, ResultExporter::Format format)
{
	// What is on screen now, also when the result is replaced before the user has chosen a file
	view->Grid()->EndEdit();
	ResultExporter::Job job{ view->Grid()->Edits(), view->Grid()->DataRows(), format };
	const char* name = format == ResultExporter::Format::Csv ? "result.csv"
		: format == ResultExporter::Format::Json ? "result.json" : "result.sql";
	if (format == ResultExporter::Format::Insert) {
		const std::string& table = job.values.Plan().table;
		const std::optional<std::string> answer = TextPrompt::Ask(Window(), "Export as INSERT Statements",
			"Table name for the statements:", table.empty() ? "table_name" : table, "Continue");
		if (!answer || answer->empty())
			return;
		job.table = *answer;
	}
	fExport = std::make_shared<const ResultExporter::Job>(std::move(job));

	const BMessenger target(this);
	BMessage message(kMessageExportTo);
	fExportPanel = std::make_unique<BFilePanel>(B_SAVE_PANEL, const_cast<BMessenger*>(&target), nullptr, 0, false,
		&message);
	fExportPanel->SetSaveText(name);
	fExportPanel->Show();
}


void
SqlTabView::ExportTo(const std::string& path, std::shared_ptr<const ResultExporter::Job> job)
{
	if (!IsBusy())
		SetStatus("Exporting…");
	RunInBackground([this, queue = fTasks, path, job = std::move(job)] {
		const std::optional<std::string> error = ResultExporter::WriteFile(path, *job);
		if (!error) {
			// Tell Tracker what kind of file it is
			BNode node(path.c_str());
			BNodeInfo(&node).SetType(job->format == ResultExporter::Format::Csv ? "text/csv"
				: job->format == ResultExporter::Format::Json ? "application/json" : "text/plain");
		}
		const size_t rowCount = job->rows.size();
		queue->Post([this, path, error, rowCount] {
			const std::string action = "Export to " + path;
			const std::string message
				= error ? "The file could not be written: " + *error : NumberText::WithThousands(rowCount) + " row(s) exported.";
			onOutput({ action, message, std::nullopt, error.has_value() });
			if (!IsBusy())
				SetStatus(error ? "" : NumberText::WithThousands(rowCount) + " row(s) exported to " + path);
			if (error)
				Question::Warn("Export", "\"" + path + "\" could not be written: " + *error);
		});
	});
}


// #pragma mark - Finding text


ResultView*
SqlTabView::FocusedResult() const
{
	for (const BView* view = Window()->CurrentFocus(); view != nullptr; view = view->Parent()) {
		if (view == fResults)
			return dynamic_cast<ResultView*>(fResults->SelectedContent());
	}
	return nullptr;
}


void
SqlTabView::Find()
{
	if (ResultView* result = FocusedResult()) {
		result->OpenFind();
		return;
	}

	// A word that is selected is what the user looks for
	const std::string selected = fEditor->Text().substr(fEditor->SelectionStart(),
		fEditor->SelectionEnd() - fEditor->SelectionStart());
	if (!selected.empty() && selected.size() <= 200 && selected.find('\n') == std::string::npos)
		fFind.SetText(selected);
	fFindBar->Set(fFind.Text(), fFind.Options());
	SetShown(fFindBar, true);
	SearchEditor(fEditor->SelectionStart(), true);
	fFindBar->FocusText();
}


void
SqlTabView::FindNext(bool isForward)
{
	if (ResultView* result = FocusedResult()) {
		result->StepFind(isForward);
		return;
	}
	if (fFindBar->IsHidden(fFindBar) || fFind.Text().empty()) {
		Find();
		return;
	}

	// From where the caret is now. The match before a place is the one before the first match behind it.
	SearchEditor(isForward ? fEditor->SelectionEnd() : fEditor->SelectionStart(), isForward);
	if (!isForward) {
		fFind.Step(false);
		ShowEditorMatches(true);
	}
}


void
SqlTabView::SearchEditor(size_t from, bool selects)
{
	fFind.Search(fEditor->Text(), from);
	ShowEditorMatches(selects);
}


void
SqlTabView::ShowEditorMatches(bool selects)
{
	const std::optional<TextSearch::Match> current = fFind.Current();
	fEditor->ShowMatches(fFind.Matches(), selects && current ? &*current : nullptr);
	fFindBar->SetStatus(fFind.StatusText(), fFind.HasError());
}


void
SqlTabView::CloseFind()
{
	SetShown(fFindBar, false);
	fEditor->ShowMatches({}, nullptr);
	fEditor->MakeFocus();
}


void
SqlTabView::FilterColumns()
{
	if (ResultView* result = dynamic_cast<ResultView*>(fResults->SelectedContent()))
		result->FocusFilter();
}


// #pragma mark - Editing results


int
SqlTabView::UnappliedEditCount(bool withKeptResults) const
{
	int count = 0;
	for (int i = 0; i < fResults->CountTabs(); i++) {
		const ResultView* view = dynamic_cast<ResultView*>(fResults->ContentAt(i));

		// Text that is still being typed counts too
		view->Grid()->EndEdit();
		if (withKeptResults || !view->isKept)
			count += view->PendingCount();
	}
	return count;
}


ResultView*
SqlTabView::FindResult(const std::shared_ptr<ResultSet>& result) const
{
	for (int i = 0; result != nullptr && i < fResults->CountTabs(); i++) {
		ResultView* view = dynamic_cast<ResultView*>(fResults->ContentAt(i));
		if (view->Result() == result)
			return view;
	}
	return nullptr;
}


void
SqlTabView::ResolveEditing(ResultView* view, const std::optional<std::string>& schema)
{
	view->schema = schema;
	const std::shared_ptr<ResultSet> result = view->Result();
	const auto show = [this, result](EditableResult plan) {
		// The tab can be closed meanwhile
		if (ResultView* view = FindResult(result))
			view->SetPlan(std::move(plan));
	};
	const SelectAnalysis analysis = SelectAnalyzer::Analyze(view->Sql());
	if (!analysis.IsEditable()) {
		show(EditableResult::ReadOnly(*analysis.readOnlyReason));
		return;
	}
	fConnection->Ask<EditableResult>(fTasks,
		[sql = view->Sql(), result, schema](MetadataService& metadata) {
			return EditableResult::Resolve(metadata, sql, result->Columns(), schema);
		},
		show, [show](const std::string& error) { show(EditableResult::ReadOnly(error)); });
}


void
SqlTabView::ApplyEdits(ResultView* view)
{
	if (IsBusy()) {
		Question::Inform("Apply Changes", "Please wait until the running statement has ended.");
		return;
	}

	// The user sees the statements with their values, and can change them
	const std::vector<EditStatement> statements = view->Grid()->Edits().Statements();
	const std::string script = EditStatements::PreviewScript(statements);
	const bool joinsTransaction = fTransaction.IsActive();
	std::string explanation = joinsTransaction
		? "These statements become part of the open transaction of this tab. They are saved when you press Commit."
		: "These statements run in one transaction: either all of them are saved, or none.";
	explanation += " You can change them here; then they run as they are written, without the check that each one finds "
		"exactly one row.";
	const std::optional<std::string> reviewed
		= ReviewWindow::Edit(Window(), "Apply Changes", explanation, script, "Apply");
	if (!reviewed)
		return;

	// A script that was left as it is runs with its values as parameters
	std::function<EditRunner::Outcome(DbSession&)> run;
	if (EditStatements::IsSameScript(*reviewed, script)) {
		run = [statements, joinsTransaction](DbSession& session) {
			return EditRunner::Run(session, statements, joinsTransaction);
		};
	} else {
		std::vector<std::string> changed;
		for (const SqlStatement& statement : SqlStatementSplitter::Split(*reviewed))
			changed.push_back(statement.text);
		if (changed.empty())
			return;
		if (const std::optional<std::string> problem = EditRunner::FindScriptProblem(changed)) {
			Question::Warn("Apply Changes", *problem);
			return;
		}
		run = [changed, joinsTransaction](DbSession& session) {
			return EditRunner::RunScript(session, changed, joinsTransaction);
		};
	}

	view->SetLocked(true);
	const auto outcome = std::make_shared<EditRunner::Outcome>();
	Perform("Applying the changes…", [run, outcome](DbSession& session) { *outcome = run(session); },
		[this, outcome, result = view->Result()](const std::optional<SessionFailure>& failure) {
			if (failure)
				outcome->errorMessage = failure->message;
			EditsApplied(result, *outcome);
		});
}


void
SqlTabView::EditsApplied(const std::shared_ptr<ResultSet>& result, const EditRunner::Outcome& outcome)
{
	ResultView* view = FindResult(result);
	view->SetLocked(false);

	// After an error the edits stay, so the user can correct them
	if (!outcome.Succeeded()) {
		const std::string message = (outcome.errorNumber != 0 ? "Error " + std::to_string(outcome.errorNumber) + ": " : "")
			+ *outcome.errorMessage;
		onOutput({ "Apply changes", message + " None of the changes was saved.", std::nullopt, true });
		if (outcome.isTransactionLost) {
			if (fTransaction.StatementFailed(outcome.errorNumber) == TransactionState::Note::RolledBackByDeadlock)
				ReportTransaction("Because of the deadlock, the server has undone the whole transaction.");
			else
				SessionLost();
			UpdateTransaction();
		}
		Question::Warn("Apply Changes", message + "\n\nYour changes are still in the grid.");
		return;
	}

	for (const StatementResult& statement : outcome.results)
		Record(statement);
	fTransaction.EditsApplied(outcome.results);
	UpdateTransaction();

	// The server may have changed more than was typed, so the rows are read again
	view->Grid()->AcceptEdits("the changes were saved");
	view->SetPlan(EditableResult::ReadOnly("the changes were saved, but the rows were not read again"));
	ReadAgain(view);
}


void
SqlTabView::ReadAgain(ResultView* view)
{
	fReplacedResult = view->Result();
	SessionSettings settings = Settings();
	if (view->schema)
		settings.schema = view->schema;
	Start(SqlStatementSplitter::Split(view->Sql()), settings);
}


// #pragma mark - Transactions


SessionSettings
SqlTabView::Settings() const
{
	return { fSchema, fTransaction.IsAutoCommit(), fTransaction.HasPending() || fTransaction.IsExplicit() };
}


ScriptListener
SqlTabView::NoteListener()
{
	ScriptListener listener;
	listener.onNote = [this](const std::string& message) { onOutput({ "Connect", message, std::nullopt, false }); };
	listener.onSessionLost = [this] { SessionLost(); };
	return listener;
}


void
SqlTabView::Perform(const std::string& status, std::function<void(DbSession&)> job,
	std::function<void(const std::optional<SessionFailure>&)> done)
{
	fIsPerforming = true;
	fIsStopping = false;
	SetStatus(status);
	UpdateButtons();
	fSession->Perform(fTasks, Settings(), NoteListener(), std::move(job),
		[this, done = std::move(done)](const std::optional<SessionFailure>& failure) {
			fIsPerforming = false;
			fWasStopped = fIsStopping;
			fIsStopping = false;
			SetStatus("");
			UpdateButtons();
			if (failure && failure->isConnectionLost)
				SessionLost();
			done(failure);
		});
}


void
SqlTabView::EndTransaction(const std::string& statement, bool turnsAutoCommitOn, std::function<void()> then)
{
	const int count = fTransaction.PendingCount();
	const bool isCommit = statement == "COMMIT";
	Perform(isCommit ? "Committing…" : "Rolling back…",
		[statement, turnsAutoCommitOn](DbSession& session) {
			session.Execute(statement);
			if (turnsAutoCommitOn)
				session.Execute("SET autocommit = 1");
		},
		[this, statement, turnsAutoCommitOn, count, isCommit, then = std::move(then)](
			const std::optional<SessionFailure>& failure) {
			if (failure) {
				onOutput({ statement, failure->message, std::nullopt, true });
				UpdateTransaction();
				Question::Warn(isCommit ? "Commit" : "Roll Back", failure->message);
				return;
			}
			onOutput({ statement, NumberText::WithThousands(count) + (isCommit ? " statement(s) saved." : " statement(s) undone."),
				std::nullopt, false });
			fTransaction.Ended();
			if (turnsAutoCommitOn)
				fTransaction.SetAutoCommit(true);
			UpdateTransaction();
			if (then)
				then();
		});
}


void
SqlTabView::Commit()
{
	if (!IsBusy() && fTransaction.IsActive())
		EndTransaction("COMMIT", false);
}


void
SqlTabView::Rollback()
{
	if (IsBusy() || !fTransaction.IsActive())
		return;
	if (fTransaction.HasPending() && !Question::Confirm("Roll Back", "Undo the "
			+ NumberText::WithThousands(fTransaction.PendingCount()) + " uncommitted statement(s) of \"" + fBaseTitle
			+ "\"? This cannot be undone.", "Roll back")) {
		return;
	}
	EndTransaction("ROLLBACK", false);
}


SqlTabView::PendingAnswer
SqlTabView::AskAboutPending(const std::string& title, const std::string& reason)
{
	const int answer = Question::Ask(title, "\"" + fBaseTitle + "\" has "
		+ NumberText::WithThousands(fTransaction.PendingCount()) + " uncommitted statement(s). " + reason,
		{ "Cancel", "Roll back", "Commit" });
	return answer == 2 ? PendingAnswer::Commit : answer == 1 ? PendingAnswer::Rollback : PendingAnswer::Cancel;
}


void
SqlTabView::SetAutoCommit(bool isAutoCommit)
{
	if (IsBusy() || isAutoCommit == fTransaction.IsAutoCommit()) {
		UpdateTransaction();
		return;
	}

	// The server would commit what is waiting, so the user decides first
	if (isAutoCommit && fTransaction.HasPending()) {
		const PendingAnswer answer
			= AskAboutPending("Auto-commit", "What should happen to them before auto-commit is turned on?");
		if (answer == PendingAnswer::Cancel)
			UpdateTransaction();
		else
			EndTransaction(answer == PendingAnswer::Commit ? "COMMIT" : "ROLLBACK", true);
		return;
	}

	// A session that is opened later starts with the mode of the tab
	if (!fSession->IsOpen()) {
		fTransaction.SetAutoCommit(isAutoCommit);
		UpdateTransaction();
		return;
	}
	const std::string statement = std::string("SET autocommit = ") + (isAutoCommit ? "1" : "0");
	Perform("Changing the commit mode…", [statement](DbSession& session) { session.Execute(statement); },
		[this, isAutoCommit](const std::optional<SessionFailure>& failure) {
			if (failure)
				Question::Warn("Auto-commit", failure->message);
			else
				fTransaction.SetAutoCommit(isAutoCommit);
			UpdateTransaction();
		});
}


void
SqlTabView::ShowPending()
{
	if (IsBusy() || !fTransaction.HasPending())
		return;
	const int answer = ReviewWindow::Choose(Window(), "Uncommitted Changes",
		"These statements of \"" + fBaseTitle + "\" wait in its transaction. Commit saves them, Roll back undoes them.",
		FormatPending(fTransaction, LocalTimeText), { "Close", "Roll back", "Commit" });
	if (answer == 1)
		Rollback();
	else if (answer == 2)
		Commit();
}


void
SqlTabView::ReportTransaction(const std::string& message, bool isError)
{
	onOutput({ "Transaction", message, std::nullopt, isError });
}


void
SqlTabView::SessionLost()
{
	if (fTransaction.SessionLost()) {
		ReportTransaction("The connection was lost, so the server has undone everything in this tab that was not "
			"committed.");
	}
	UpdateTransaction();
}


void
SqlTabView::UpdateTransaction()
{
	fAutoCommitBox->SetValue(fTransaction.IsAutoCommit() ? B_CONTROL_ON : B_CONTROL_OFF);
	if (fTransaction.IsActive() == fTransactionBar->IsHidden(fTransactionBar))
		fTransaction.IsActive() ? fTransactionBar->Show() : fTransactionBar->Hide();
	std::string text = fTransaction.IsAutoCommit() ? "Transaction open" : "Manual commit";
	text += fTransaction.HasPending()
		? ": " + NumberText::WithThousands(fTransaction.PendingCount()) + " uncommitted statement(s)" : ": nothing to commit";
	fTransactionText->SetText(text.c_str());
	UpdateButtons();
}


void
SqlTabView::UpdateButtons()
{
	const bool isIdle = !IsBusy();
	fExecuteAllButton->SetEnabled(isIdle);
	fExecuteCurrentButton->SetEnabled(isIdle);
	fExplainButton->SetEnabled(isIdle);
	fTipsButton->SetEnabled(isIdle);
	fStopButton->SetEnabled((fIsRunning || fIsPerforming) && !fIsStopping);
	fAutoCommitBox->SetEnabled(isIdle);
	fPendingButton->SetEnabled(isIdle && fTransaction.HasPending());

	// Also without changes: a SELECT keeps the transaction's view of the data until it ends
	fRollbackButton->SetEnabled(isIdle);
	fCommitButton->SetEnabled(isIdle);
	fSchemaField->SetEnabled(isIdle);
}


void
SqlTabView::SetStatus(const std::string& text)
{
	fStatusText = text;
	fStatus->SetText(OneLine(text, 500).c_str());
}


// #pragma mark - Files


void
SqlTabView::Save()
{
	if (fFilePath)
		WriteFile(*fFilePath);
	else
		SaveAs();
}


void
SqlTabView::SaveAs()
{
	// The panel stays on the folder of the file
	const BMessenger target(this);
	BMessage message(kMessageSaveRequested);
	entry_ref folder;
	bool hasFolder = false;
	if (fFilePath) {
		BPath path(fFilePath->c_str());
		hasFolder = path.GetParent(&path) == B_OK && get_ref_for_path(path.Path(), &folder) == B_OK;
	}
	fSavePanel = std::make_unique<BFilePanel>(B_SAVE_PANEL, const_cast<BMessenger*>(&target), hasFolder ? &folder : nullptr,
		0, false, &message);
	fSavePanel->SetSaveText(fFilePath ? FileNameOf(*fFilePath).c_str() : (fBaseTitle + ".sql").c_str());
	fSavePanel->Show();
}


bool
SqlTabView::WriteFile(const std::string& path)
{
	if (const std::optional<std::string> error = TextFile::Write(path, fEditor->Text())) {
		Question::Warn("Save", "The file \"" + path + "\" could not be saved: " + *error);
		return false;
	}

	// Tell Tracker what kind of file it is, unless it already knows
	BNode node(path.c_str());
	BNodeInfo info(&node);
	char type[B_MIME_TYPE_LENGTH];
	if (info.GetType(type) != B_OK)
		info.SetType("text/plain");

	fFilePath = path;
	fIsModified = false;
	TitleChanged();
	Changed();
	return true;
}


void
SqlTabView::AskToClose(std::function<void()> close)
{
	// Edits in the results
	if (const int editCount = UnappliedEditCount(); editCount > 0 && !Question::Confirm("Close SQL Tab",
			NumberText::WithThousands(editCount) + " row(s) in the results have changes that were not applied. Close the tab "
			"and lose them?", "Close")) {
		return;
	}

	// Changes that wait for COMMIT. The server undoes them when the session ends.
	if (fTransaction.HasPending()) {
		if (IsBusy()) {
			if (!Question::Confirm("Close SQL Tab", "A statement is running, and uncommitted changes will be undone. Close the "
					"tab?", "Close")) {
				return;
			}
		} else {
			const PendingAnswer answer
				= AskAboutPending("Close SQL Tab", "What should happen to them before the tab is closed?");
			if (answer == PendingAnswer::Cancel)
				return;
			if (answer == PendingAnswer::Commit) {
				// The tab is closed by a message of its own, because this runs inside its task queue
				EndTransaction("COMMIT", false, [this, close] {
					fCloseAfterCommit = [this, close] { AskToClose(close); };
					BMessenger(this).SendMessage(kMessageCloseNow);
				});
				return;
			}
		}
	}

	// Nothing to lose: no text, or the text is in its file
	if (fFilePath ? !fIsModified : Ascii::Trim(fEditor->Text()).empty()) {
		close();
		return;
	}
	const int answer = Question::Ask("Close SQL Tab", "Save the text of \"" + Title() + "\" before closing it?",
		{ "Cancel", "Don't save", "Save" });
	if (answer == 1) {
		close();
	} else if (answer == 2 && fFilePath) {
		if (WriteFile(*fFilePath))
			close();
	} else if (answer == 2) {
		// The tab closes when the file is written, and stays when the user closes the panel
		SaveAs();
		fCloseAfterSave = std::move(close);
	}
}

} // namespace spyhop
