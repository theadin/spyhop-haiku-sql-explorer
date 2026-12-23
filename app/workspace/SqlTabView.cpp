#include "app/workspace/SqlTabView.h"

#include <Button.h>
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

#include "app/AppServices.h"
#include "app/connection/ServerConnection.h"
#include "app/editor/SqlEditor.h"
#include "app/grid/ResultGrid.h"
#include "app/support/ClipboardText.h"
#include "app/support/Colours.h"
#include "app/support/Question.h"
#include "app/support/TabPanel.h"
#include "app/workspace/ResultView.h"
#include "core/db/QueryProgressText.h"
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
constexpr uint32 kMessageTick = 'stck';
constexpr uint32 kMessageSchema = 'ssch';
constexpr uint32 kMessageRowLimit = 'slim';
constexpr uint32 kMessageSaveRequested = 'ssav';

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

} // namespace


SqlTabView::SqlTabView(const std::shared_ptr<ServerConnection>& connection, const std::shared_ptr<TaskQueue>& tasks,
	const SqlTabState& state)
	:
	BGroupView("sql tab", B_VERTICAL, 0),
	fConnection(connection),
	fTasks(tasks),
	fSession(TabSession::Create(connection)),
	fBaseTitle(state.title),
	fFilePath(state.filePath),
	fSchema(state.schema),
	fIsModified(state.isModified),
	fEditor(new SqlEditor("editor")),
	fResults(new TabPanel("results"))
{
	// The buttons and menus above the editor
	fExecuteAllButton = new BButton("all", "Execute all", new BMessage(kMessageAll));
	fExecuteCurrentButton = new BButton("current", "Execute current", new BMessage(kMessageCurrent));
	fStopButton = new BButton("stop", "Stop", new BMessage(kMessageStop));
	fExplainButton = new BButton("explain", "Explain", new BMessage(kMessageExplain));
	fExecuteAllButton->SetToolTip("Runs the selected text, or the whole script");
	fExecuteCurrentButton->SetToolTip("Runs the selected text, or the statement the caret is in");
	fExplainButton->SetToolTip("Shows how the server would run the current statement");
	fSchemaMenu = new BPopUpMenu("schema", false, false);
	fRowLimitMenu = new BPopUpMenu("row limit", false, false);
	fSchemaField = new BMenuField("schema field", "Schema:", fSchemaMenu);
	fRowLimitField = new BMenuField("row limit field", "Rows:", fRowLimitMenu);
	fRowLimitField->SetToolTip("The most rows that are read for a statement without a LIMIT of its own");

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
	split->AddChild(fEditor, 2);
	split->AddChild(fResults, 3);
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.SetInsets(B_USE_SMALL_SPACING, 4, B_USE_SMALL_SPACING, 4)
			.Add(fExecuteAllButton)
			.Add(fExecuteCurrentButton)
			.Add(fStopButton)
			.Add(fExplainButton)
			.AddGlue()
			.Add(fSchemaField)
			.Add(fRowLimitField)
		.End()
		.Add(split)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.SetInsets(B_USE_SMALL_SPACING, 2, B_USE_SMALL_SPACING, 2)
			.Add(fStatus)
			.Add(fProgress)
		.End();
	fProgress->Hide();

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
	};
	fEditor->onFilesDropped = [this](const std::vector<entry_ref>& files) {
		if (onFilesDropped)
			onFilesDropped(files);
	};

	// The result tabs
	fResults->onCloseRequested = [this](int index) {
		if (fIsRunning)
			return;
		fResults->RemoveTab(index);
	};
	fResults->onContextMenu = [this](int index, BPoint screenWhere) {
		if (index >= 0)
			ShowResultMenu(index, screenWhere);
	};

	if (fSchema)
		fConnection->Completion().RequestSchema(*fSchema);
	SetSchema(fSchema);
	UpdateRowLimitLabel();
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
	for (BButton* button : { fExecuteAllButton, fExecuteCurrentButton, fStopButton, fExplainButton })
		button->SetTarget(this);
}


void
SqlTabView::MessageReceived(BMessage* message)
{
	switch (message->what) {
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
				UpdateRowLimitLabel();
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
		item->SetEnabled(!fIsRunning);
		fSchemaMenu->AddItem(item);
	}
	fSchemaMenu->SetTargetForItems(this);

	fRowLimitMenu->RemoveItems(0, fRowLimitMenu->CountItems(), true);
	for (const int limit : { 100, 1000, 10000, 100000, 1000000, 0 }) {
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
	if (!target || fIsRunning || fIsChecking)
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
SqlTabView::RunQuery(const std::string& sql)
{
	if (!fIsRunning && !fIsChecking)
		Run(SqlStatementSplitter::Split(sql), std::nullopt);
}


// Asks before statements that can do damage: UPDATE and DELETE without a WHERE that uses the primary key, and for a whole
// script also everything else that is not a SELECT. A single statement the user picked is a deliberate choice.
void
SqlTabView::CheckAndRun(const std::string& sql, size_t start, bool isWholeScript, const std::string& title)
{
	const std::vector<SqlStatement> statements = SqlStatementSplitter::Split(sql);
	if (fIsRunning || fIsChecking || statements.empty())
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
	RemoveOldResults();
	fIsRunning = true;
	fIsStopping = false;
	fHasChangedStructure = false;
	fMonitor = nullptr;
	fLiveResults.clear();
	fStatements = statements;
	fStatementIndex = 0;
	if (highlight) {
		fEditor->Highlight(highlight->first, highlight->second);
		fHighlightStart = system_time();
		fIsHighlighted = true;
	}
	SetStatus("Connecting…");
	UpdateButtons();
	const BMessage tick(kMessageTick);
	fTicker = std::make_unique<BMessageRunner>(BMessenger(this), &tick, kTickInterval);

	ScriptListener listener;
	listener.onNote = [this](const std::string& message) { onOutput({ "Connect", message, std::nullopt, false }); };
	listener.onStatementStarted = [this](int index, const std::shared_ptr<QueryRunMonitor>& monitor) {
		fStatementIndex = index;
		fMonitor = monitor;
		fLiveResults.clear();
		ShowProgress();
	};
	listener.onStatementFinished = [this](int index, const std::shared_ptr<StatementResult>& result) {
		StatementFinished(index, *result);
	};
	listener.onFinished = [this](const std::optional<std::string>& schema, const std::optional<std::string>& error) {
		RunFinished(schema, error);
	};
	fSession->Run(fTasks, std::move(statements), fSchema, AppServices::Get().settings.rowLimit, std::move(listener));
}


void
SqlTabView::Stop()
{
	if (!fIsRunning || fIsStopping)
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


void
SqlTabView::ShowNewResults()
{
	if (fMonitor == nullptr)
		return;

	// A tab for each result that started to arrive
	const std::vector<std::shared_ptr<ResultSet>> resultSets = fMonitor->StartedResultSets();
	for (size_t i = fLiveResults.size(); i < resultSets.size(); i++) {
		ResultView* view = new ResultView(resultSets[i], fStatements[fStatementIndex].text);
		fLiveResults.push_back(view);
		fResults->AddTab(view, "Result " + std::to_string(++fResultNumber));
		const int index = fResults->CountTabs() - 1;
		fResults->SetTabToolTip(index, OneLine(view->Sql(), 400));
		fResults->Select(index);
	}

	// Only the last one can still grow
	if (!fLiveResults.empty())
		fLiveResults.back()->Update();
}


void
SqlTabView::StatementFinished(int index, const StatementResult& result)
{
	fStatementIndex = index;
	ShowNewResults();
	for (ResultView* view : fLiveResults)
		view->Finish(result);
	fLiveResults.clear();
	fMonitor = nullptr;
	Record(result);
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

	// A USE in the script changed the schema of the tab
	if (schema)
		SetSchema(schema);
	UpdateButtons();
	if (fHasChangedStructure && onStructureChanged)
		onStructureChanged();
}


void
SqlTabView::RemoveOldResults()
{
	for (int i = fResults->CountTabs() - 1; i >= 0; i--) {
		if (!dynamic_cast<ResultView*>(fResults->ContentAt(i))->isKept)
			fResults->RemoveTab(i);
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
	close->SetEnabled(!fIsRunning);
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
		fResults->RemoveTab(index);
	}
}


void
SqlTabView::UpdateButtons()
{
	const bool isIdle = !fIsRunning && !fIsChecking;
	fExecuteAllButton->SetEnabled(isIdle);
	fExecuteCurrentButton->SetEnabled(isIdle);
	fExplainButton->SetEnabled(isIdle);
	fStopButton->SetEnabled(fIsRunning && !fIsStopping);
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
