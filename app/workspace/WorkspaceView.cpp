#include "app/workspace/WorkspaceView.h"

#include <Entry.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <SplitView.h>
#include <Window.h>

#include <algorithm>

#include "app/AppServices.h"
#include "app/admin/AdminPage.h"
#include "app/dump/ImportPage.h"
#include "app/connection/ServerConnection.h"
#include "app/designer/TableDesignerView.h"
#include "app/editor/SqlEditor.h"
#include "app/snippets/SnippetsView.h"
#include "app/support/ClipboardText.h"
#include "app/support/Question.h"
#include "app/support/TabPanel.h"
#include "app/support/TextPrompt.h"
#include "app/workspace/LogViews.h"
#include "app/workspace/NavigatorView.h"
#include "app/workspace/SqlTabView.h"
#include "app/workspace/SqlTextWindow.h"
#include "core/sql/ObjectTemplates.h"
#include "core/sql/SqlIdentifier.h"
#include "core/store/TextFile.h"
#include "core/text/NumberText.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageSaveTimer = 'wtmr';
constexpr uint32 kMessageFilesChosen = 'wfil';

// The session is written this long after the last change (microseconds)
constexpr bigtime_t kSaveDelay = 2000000;

using Kind = NavigatorNode::Kind;


// The word for an object in SQL and in questions
const char*
KeywordOf(Kind kind)
{
	switch (kind) {
		case Kind::Schema:
			return "SCHEMA";
		case Kind::View:
			return "VIEW";
		case Kind::Procedure:
			return "PROCEDURE";
		case Kind::Function:
			return "FUNCTION";
		case Kind::Trigger:
			return "TRIGGER";
		case Kind::Event:
			return "EVENT";
		default:
			return "TABLE";
	}
}


Kind
FolderOf(Kind kind)
{
	return static_cast<Kind>(static_cast<int>(Kind::TablesFolder) + static_cast<int>(kind) - static_cast<int>(Kind::Table));
}

} // namespace


WorkspaceView::WorkspaceView(const std::shared_ptr<ServerConnection>& connection)
	:
	BGroupView("workspace", B_VERTICAL, 0),
	fConnection(connection),
	fSnippets(new SnippetsView()),
	fSideTabs(new TabPanel("side tabs")),
	fTabs(new TabPanel("sql tabs")),
	fBottomTabs(new TabPanel("logs")),
	fOutput(new OutputView()),
	fHistory(new HistoryView(connection->Profile().id)),
	fMainSplit(new BSplitView(B_HORIZONTAL, 5)),
	fRightSplit(new BSplitView(B_VERTICAL, 5))
{
	fBottomTabs->AddTab(fOutput, "Output", false);
	fBottomTabs->AddTab(fHistory, "History", false);
	fBottomTabs->SetExplicitMinSize(BSize(100, 60));
	fTabs->SetExplicitMinSize(BSize(200, 150));
	fRightSplit->AddChild(fTabs, 4);
	fRightSplit->AddChild(fBottomTabs, 1);
	AddChild(fMainSplit);

	fTabs->onSelected = [this](int) { TabSelected(); };
	fTabs->onCloseRequested = [this](int index) { CloseTab(index); };
	fTabs->onDoubleClick = [this](int index) {
		// Beside the tabs
		if (index < 0)
			AddTab();
	};
	fSnippets->onInsert = [this](const std::string& sql) {
		if (SqlTabView* tab = CurrentTab()) {
			tab->Editor()->InsertAtCaret(sql);
			tab->Editor()->MakeFocus();
		} else
			AddTab(sql);
	};
	fSnippets->onOpenInNewTab = [this](const std::string& sql) { AddTab(sql); };
	fHistory->onInvoked = [this](const std::string& sql) {
		SqlTabView* tab = CurrentTab() != nullptr ? CurrentTab() : AddTab();
		tab->Editor()->AppendStatement(sql);
		tab->Editor()->MakeFocus();
	};
}


void
WorkspaceView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	if (fNavigator != nullptr)
		return;

	// The navigator's questions are answered through this view, so it can only be made when the view is in a window
	fTasks = std::make_shared<TaskQueue>(BMessenger(this));
	fNavigator = new NavigatorView(fConnection, fTasks);
	fNavigator->onInvoked = [this](const NavigatorNode& node) {
		if (node.kind == Kind::Table || node.kind == Kind::View)
			ShowRows(node.schema, node.name);
		else
			ShowDefinition(node);
	};
	fNavigator->onContextMenu = [this](const NavigatorNode* node, BPoint where) { ShowNavigatorMenu(node, where); };
	fSideTabs->AddTab(fNavigator, "Schemas", false);
	fSideTabs->AddTab(fSnippets, "Snippets", false);
	fSideTabs->SetExplicitMinSize(BSize(120, B_SIZE_UNSET));
	fMainSplit->AddChild(fSideTabs, 2);
	fMainSplit->AddChild(fRightSplit, 7);
}


void
WorkspaceView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case TaskQueue::kMessageRunTasks:
			fTasks->RunAll();
			break;

		case kMessageSaveTimer:
			if (fSessionChangeTime != 0 && system_time() - fSessionChangeTime >= kSaveDelay)
				SaveSession();
			if (fResultsChangeTime != 0 && system_time() - fResultsChangeTime >= resultsSaveDelay)
				SaveResults(true);
			break;

		case kMessageFilesChosen:
		case B_SIMPLE_DATA: {
			// Chosen in the file panel, or dropped from Tracker
			std::vector<entry_ref> files;
			entry_ref file;
			for (int32 i = 0; message->FindRef("refs", i, &file) == B_OK; i++)
				files.push_back(file);
			OpenFiles(files);
			break;
		}

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
WorkspaceView::Opened(bool withResults)
{
	// The SQL tabs of the last time, or one empty tab
	fIsRestoring = true;
	const SessionState session = AppServices::Get().sessions.Load(fConnection->Profile().id);
	for (SqlTabState state : session.tabs) {
		int number = 0;
		if (std::sscanf(state.title.c_str(), "SQL %d", &number) == 1)
			fLastTabNumber = std::max(fLastTabNumber, number);
		if (!state.schema)
			state.schema = fConnection->defaultSchema;
		AddTabWithState(state);
	}
	if (session.tabs.empty())
		AddTab();
	fTabs->Select(session.selectedTab);
	fIsRestoring = false;
	TabSelected();

	const BMessage tick(kMessageSaveTimer);
	fSaveTimer = std::make_unique<BMessageRunner>(BMessenger(this), &tick, kSaveDelay / 2);
	fNavigator->Reload();
	if (withResults)
		ReadResults();
}


void
WorkspaceView::Activated()
{
	if (SqlTabView* tab = CurrentTab())
		tab->Editor()->MakeFocus();
}


std::string
WorkspaceView::UnsavedWork() const
{
	int editCount = 0;
	int statementCount = 0;
	for (const SqlTabView* tab : SqlTabs()) {
		editCount += tab->UnappliedEditCount();
		statementCount += tab->Transaction().PendingCount();
	}
	std::string unapplied;
	std::string running;
	for (int i = 0; i < fTabs->CountTabs(); i++) {
		const WorkspaceDocument* document = dynamic_cast<WorkspaceDocument*>(fTabs->ContentAt(i));
		if (document != nullptr && document->HasUnappliedChanges())
			unapplied += (unapplied.empty() ? "\"" : ", \"") + document->Title() + "\"";
		if (document != nullptr && !document->RunningWork().empty())
			running += "\n  • " + document->RunningWork();
	}
	std::string text;
	if (statementCount > 0)
		text += "\n  • " + NumberText::WithThousands(statementCount) + " uncommitted statement(s) will be rolled back";
	if (editCount > 0)
		text += "\n  • " + NumberText::WithThousands(editCount) + " edited row(s) in the results will not be saved";
	if (!unapplied.empty())
		text += "\n  • changes that were not applied in " + unapplied;
	return text + running;
}


void
WorkspaceView::Closing()
{
	SaveSession();
}


bool
WorkspaceView::HandleCommand(BMessage* message)
{
	// These need no SQL tab
	if (message->what == kMessageNewSqlTab) {
		AddTab();
		return true;
	}
	if (message->what == kMessageOpenFile) {
		const BMessenger target(this);
		BMessage chosen(kMessageFilesChosen);
		fOpenPanel = std::make_unique<BFilePanel>(B_OPEN_PANEL, const_cast<BMessenger*>(&target), nullptr, 0, true,
			&chosen);
		fOpenPanel->Show();
		return true;
	}

	static const std::pair<uint32, AdminPageKind> kPages[] = { { kMessageServerStatus, AdminPageKind::Status },
		{ kMessageProcesses, AdminPageKind::Processes }, { kMessageUsers, AdminPageKind::Users },
		{ kMessageVariables, AdminPageKind::Variables },
		{ kMessageExport, AdminPageKind::Export }, { kMessageImport, AdminPageKind::Import } };
	for (const auto& [what, kind] : kPages) {
		if (message->what == what) {
			OpenAdminPage(kind);
			return true;
		}
	}
	if (message->what == kMessageCloseSqlTab) {
		CloseTab(fTabs->Selection());
		return true;
	}

	SqlTabView* tab = CurrentTab();
	if (tab == nullptr)
		return false;
	switch (message->what) {
		case kMessageSaveFile:
			tab->Save();
			return true;
		case kMessageSaveFileAs:
			tab->SaveAs();
			return true;
		case kMessageExecuteAll:
			tab->ExecuteAll();
			return true;
		case kMessageExecuteCurrent:
			tab->ExecuteCurrent();
			return true;
		case kMessageStop:
			tab->Stop();
			return true;
		case kMessageExplain:
			tab->Explain();
			return true;
		case kMessageTips:
			tab->Tips();
			return true;
		case kMessageCommit:
			tab->Commit();
			return true;
		case kMessageRollback:
			tab->Rollback();
			return true;
		case kMessageFind:
			tab->Find();
			return true;
		case kMessageFindNext:
		case kMessageFindPrevious:
			tab->FindNext(message->what == kMessageFindNext);
			return true;
		case kMessageFilterColumns:
			tab->FilterColumns();
			return true;
		case kMessageToggleComment:
			tab->Editor()->ToggleComment();
			return true;
		case kMessageDuplicateLine:
			tab->Editor()->DuplicateLine();
			return true;
		case kMessageSuggest:
			tab->Editor()->ShowCompletions();
			return true;
	}
	return false;
}


void
WorkspaceView::MenusBeginning()
{
	if (SqlTabView* tab = CurrentTab())
		tab->MenusBeginning();
}


// #pragma mark - SQL tabs


SqlTabView*
WorkspaceView::CurrentTab() const
{
	return dynamic_cast<SqlTabView*>(fTabs->SelectedContent());
}


std::vector<SqlTabView*>
WorkspaceView::SqlTabs() const
{
	std::vector<SqlTabView*> tabs;
	for (int i = 0; i < fTabs->CountTabs(); i++) {
		if (SqlTabView* tab = dynamic_cast<SqlTabView*>(fTabs->ContentAt(i)))
			tabs.push_back(tab);
	}
	return tabs;
}


SqlTabView*
WorkspaceView::AddTab(const std::string& sql, const std::optional<std::string>& schema)
{
	SqlTabState state;
	state.title = "SQL " + std::to_string(++fLastTabNumber);
	state.text = sql;
	state.schema = schema ? schema : CurrentTab() != nullptr ? CurrentTab()->Schema() : fConnection->defaultSchema;
	SqlTabView* tab = AddTabWithState(state);
	fTabs->Select(fTabs->CountTabs() - 1);
	tab->Editor()->MakeFocus();
	MarkSessionChanged();
	return tab;
}


SqlTabView*
WorkspaceView::AddTabWithState(const SqlTabState& state)
{
	SqlTabView* tab = new SqlTabView(fConnection, state);
	tab->onTitleChanged = [this, tab] {
		UpdateTabTitle(tab);
		if (tab == CurrentTab()) {
			fNavigator->Tree().SetActiveSchema(tab->Schema());
			fNavigator->UpdateRows();
		}
	};
	tab->onChanged = [this] { MarkSessionChanged(); };
	tab->onResultsChanged = [this] { fResultsChangeTime = system_time(); };
	tab->onOutput = [this](const OutputView::Entry& entry) { fOutput->Add(entry); };
	tab->onHistory = [this](const QueryHistoryEntry& entry) { fHistory->Add(entry); };
	tab->onStructureChanged = [this] { RefreshNavigator(); };
	tab->onFilesDropped = [this](const std::vector<entry_ref>& files) { OpenFiles(files); };
	fTabs->AddTab(tab, tab->Title());
	UpdateTabTitle(tab);
	return tab;
}


void
WorkspaceView::UpdateTabTitle(const WorkspaceDocument* document)
{
	const int index = fTabs->IndexOf(dynamic_cast<const BView*>(document));
	if (index < 0)
		return;
	fTabs->SetLabel(index, document->Title());
	fTabs->SetTabToolTip(index, document->ToolTipText());
}


void
WorkspaceView::TabSelected()
{
	// The schema of the tab is bold in the navigator
	SqlTabView* tab = CurrentTab();
	if (fIsRestoring || fNavigator == nullptr)
		return;
	fNavigator->Tree().SetActiveSchema(tab != nullptr ? tab->Schema() : std::nullopt);
	fNavigator->UpdateRows();
	if (tab != nullptr)
		tab->Editor()->MakeFocus();
	MarkSessionChanged();
}


void
WorkspaceView::CloseTab(int index)
{
	WorkspaceDocument* document = dynamic_cast<WorkspaceDocument*>(fTabs->ContentAt(index));
	if (document == nullptr)
		return;
	document->AskToClose([this, content = fTabs->ContentAt(index)] {
		// It may have moved while the user was choosing a file
		const int index = fTabs->IndexOf(content);
		if (index < 0)
			return;
		fTabs->RemoveTab(index);
		MarkSessionChanged();
		fResultsChangeTime = system_time();
	});
}


void
WorkspaceView::OpenFiles(const std::vector<entry_ref>& files)
{
	std::string problems;
	for (const entry_ref& file : files) {
		const BPath path(&file);

		// A file that is already open is shown
		bool isOpen = false;
		for (const SqlTabView* tab : SqlTabs()) {
			if (tab->ToolTipText() == path.Path()) {
				fTabs->Select(fTabs->IndexOf(tab));
				isOpen = true;
			}
		}
		if (isOpen)
			continue;

		const TextFile::Content content = TextFile::Read(path.Path());
		if (!content.text) {
			problems += (problems.empty() ? "" : "\n") + std::string(file.name) + ": " + content.error;
			continue;
		}
		SqlTabState state;
		state.title = "SQL " + std::to_string(++fLastTabNumber);
		state.text = *content.text;
		state.filePath = path.Path();
		state.schema = CurrentTab() != nullptr ? CurrentTab()->Schema() : fConnection->defaultSchema;
		AddTabWithState(state);
		fTabs->Select(fTabs->CountTabs() - 1);
		MarkSessionChanged();
	}
	if (!problems.empty())
		Question::Warn("Open SQL File", "These files could not be opened:\n\n" + problems);
}


void
WorkspaceView::MarkSessionChanged()
{
	if (!fIsRestoring)
		fSessionChangeTime = system_time();
}


void
WorkspaceView::SaveResults(bool inBackground)
{
	// Only when the user wants them back
	fResultsChangeTime = 0;
	const AppSettings& settings = AppServices::Get().settings;
	if (fIsReadingResults || !settings.reopenConnections || !settings.reopenResults)
		return;

	// Collecting them is quick: the rows are not copied, and never change
	std::vector<SavedResult> results;
	const std::vector<SqlTabView*> tabs = SqlTabs();
	for (size_t i = 0; i < tabs.size(); i++) {
		for (SavedResult& result : tabs[i]->ResultsToSave()) {
			result.tabIndex = static_cast<int>(i);
			result.tabTitle = tabs[i]->State().title;
			results.push_back(std::move(result));
		}
	}
	const auto save = [results = std::move(results), id = fConnection->Profile().id,
			ticket = AppServices::Get().results.NextTicket()] {
		AppServices::Get().results.Save(id, results, ticket);
	};
	if (inBackground)
		RunInBackground(save);
	else
		save();
}


void
WorkspaceView::ReadResults()
{
	fIsReadingResults = true;
	RunInBackground([this, tasks = fTasks, id = fConnection->Profile().id] {
		const std::vector<SavedResult> results = AppServices::Get().results.Load(id);
		tasks->Post([this, results] {
			fIsReadingResults = false;

			// The tab at the same place, unless the list of tabs was saved later than the results and has changed
			std::map<SqlTabView*, std::vector<SavedResult>> resultsOfTabs;
			const std::vector<SqlTabView*> tabs = SqlTabs();
			for (const SavedResult& result : results) {
				const auto fits = [&](SqlTabView* tab) { return tab->State().title == result.tabTitle; };
				auto place = tabs.end();
				if (result.tabIndex >= 0 && result.tabIndex < static_cast<int>(tabs.size()) && fits(tabs[result.tabIndex]))
					place = tabs.begin() + result.tabIndex;
				else
					place = std::find_if(tabs.begin(), tabs.end(), fits);
				if (place != tabs.end())
					resultsOfTabs[*place].push_back(result);
			}
			for (const auto& [tab, resultsOfTab] : resultsOfTabs)
				tab->ShowSavedResults(resultsOfTab);
		});
	});
}


void
WorkspaceView::SaveSession()
{
	SessionState session;

	// Only the SQL tabs come back
	for (SqlTabView* tab : SqlTabs()) {
		if (tab == fTabs->SelectedContent())
			session.selectedTab = static_cast<int>(session.tabs.size());
		session.tabs.push_back(tab->State());
	}

	// A failure is tried again with the next change
	AppServices::Get().sessions.Save(fConnection->Profile().id, session);
	fSessionChangeTime = 0;
}


// #pragma mark - Table designer


TableDesignerView*
WorkspaceView::OpenDesigner(const std::string& schema, const std::optional<std::string>& table)
{
	// A table is designed in one tab only
	for (int i = 0; i < fTabs->CountTabs() && table; i++) {
		TableDesignerView* designer = dynamic_cast<TableDesignerView*>(fTabs->ContentAt(i));
		if (designer != nullptr && designer->Schema() == schema && designer->TableName() == table) {
			fTabs->Select(i);
			return designer;
		}
	}

	TableDesignerView* designer = new TableDesignerView(fConnection, schema, table);
	designer->onTitleChanged = [this, designer] { UpdateTabTitle(designer); };
	designer->onOutput = [this](const OutputView::Entry& entry) { fOutput->Add(entry); };
	designer->onApplied = [this, schema] {
		for (const Kind folder : { Kind::TablesFolder, Kind::TriggersFolder })
			fNavigator->Tree().ReloadFolder(schema, folder);
		fNavigator->UpdateRows();
		fConnection->Post([schema](ServerConnection& connection) { connection.Completion().Refresh(schema); });
	};
	fTabs->AddTab(designer, designer->Title());
	UpdateTabTitle(designer);
	fTabs->Select(fTabs->CountTabs() - 1);
	return designer;
}


// #pragma mark - Administration


AdminPage*
WorkspaceView::OpenAdminPage(AdminPageKind kind)
{
	for (int i = 0; i < fTabs->CountTabs(); i++) {
		AdminPage* page = dynamic_cast<AdminPage*>(fTabs->ContentAt(i));
		if (page != nullptr && page->Title() == TitleOf(kind)) {
			fTabs->Select(i);
			return page;
		}
	}
	AdminPage* page = CreateAdminPage(kind, fConnection);
	page->onOutput = [this](const OutputView::Entry& entry) { fOutput->Add(entry); };
	if (ImportPage* importPage = dynamic_cast<ImportPage*>(page))
		importPage->onImported = [this] { fNavigator->Reload(); };
	fTabs->AddTab(page, page->Title());
	fTabs->Select(fTabs->CountTabs() - 1);
	return page;
}


// #pragma mark - Navigator


void
WorkspaceView::RefreshNavigator()
{
	// The names for autocomplete are read again too
	fConnection->Post([](ServerConnection& connection) { connection.Completion().Refresh(); });
	fNavigator->Reload();
}


void
WorkspaceView::SetDefaultSchema(const std::string& schema)
{
	// The active tab moves to it, and tabs without a schema get it
	fConnection->defaultSchema = schema;
	for (SqlTabView* tab : SqlTabs()) {
		if (!tab->IsBusy() && (tab == CurrentTab() || !tab->Schema()))
			tab->SetSchema(schema);
	}
}


void
WorkspaceView::ShowRows(const std::string& schema, const std::string& table)
{
	const std::string sql = "SELECT * FROM " + SqlIdentifier::QuoteIfNeeded(schema) + "."
		+ SqlIdentifier::QuoteIfNeeded(table) + ";";
	AddTab(sql, schema)->RunQuery(sql);
}


void
WorkspaceView::ShowDefinition(const NavigatorNode& node)
{
	using ObjectKind = MetadataService::ObjectKind;
	const ObjectKind kind = static_cast<ObjectKind>(static_cast<int>(node.kind) - static_cast<int>(Kind::Table));
	const std::string title = node.schema + "." + node.name;
	fConnection->Ask<std::optional<std::string>>(fTasks,
		[kind, schema = node.schema, name = node.name](MetadataService& metadata) {
			return metadata.GetCreateStatement(kind, schema, name);
		},
		[this, title](std::optional<std::string> sql) {
			(new SqlTextWindow(Window(), title,
				sql.value_or("-- The server did not return a definition (check your privileges).")))->Show();
		},
		[title](const std::string& error) { Question::Warn("Definition of " + title, error); });
}


void
WorkspaceView::ReviewAndRun(const std::string& title, const std::string& explanation, const std::string& sql,
	const std::string& action, std::function<void()> done)
{
	if (!ReviewWindow::Confirm(Window(), title, explanation, sql + ";", action))
		return;
	const bigtime_t start = system_time();
	fConnection->RunChanges(fTasks, { sql },
		[this, title, sql, done = std::move(done), start](size_t, const std::optional<std::string>& error) {
			const Seconds duration((system_time() - start) / 1000000.0);
			fOutput->Add({ sql, error.value_or("Done."), duration, error.has_value() });
			if (error)
				Question::Warn(title, *error);
			else
				done();
		});
}


void
WorkspaceView::CreateSchema()
{
	const std::optional<std::string> name = TextPrompt::Ask(Window(), "Create Schema", "Name:", "", "Continue");
	if (!name || name->empty())
		return;
	ReviewAndRun("Create Schema", "This creates an empty schema on the server.",
		"CREATE SCHEMA " + SqlIdentifier::Quote(*name) + " DEFAULT CHARACTER SET utf8mb4", "Create",
		[this] { RefreshNavigator(); });
}


void
WorkspaceView::DropObject(const NavigatorNode& node)
{
	// The node can be gone when the server answers, so its names are copied
	const Kind kind = node.kind;
	const std::string schema = node.schema;
	const std::string name = node.name;
	const std::string target = kind == Kind::Schema ? SqlIdentifier::Quote(name) : SqlIdentifier::Qualified(schema, name);
	const std::string explanation = kind == Kind::Schema
		? "This deletes the schema with all its tables and their rows. It cannot be undone."
		: kind == Kind::Table ? "This deletes the table and all its rows. It cannot be undone."
		: "This deletes the object. It cannot be undone.";
	ReviewAndRun(std::string("Drop ") + name, explanation, std::string("DROP ") + KeywordOf(kind) + " " + target, "Drop",
		[this, kind, schema] {
			if (kind == Kind::Schema) {
				RefreshNavigator();
				return;
			}
			fNavigator->Tree().ReloadFolder(schema, FolderOf(kind));

			// The triggers of a table are gone with it
			if (kind == Kind::Table)
				fNavigator->Tree().ReloadFolder(schema, Kind::TriggersFolder);
			fNavigator->UpdateRows();
			fConnection->Post([schema](ServerConnection& connection) { connection.Completion().Refresh(schema); });
		});
}


void
WorkspaceView::TruncateTable(const NavigatorNode& node)
{
	ReviewAndRun("Truncate " + node.name, "This deletes all rows of the table. It cannot be undone.",
		"TRUNCATE TABLE " + SqlIdentifier::Qualified(node.schema, node.name), "Truncate", [] {});
}


void
WorkspaceView::ShowNavigatorMenu(const NavigatorNode* node, BPoint screenWhere)
{
	// Each entry comes with what it does
	BPopUpMenu menu("navigator", false, false);
	std::vector<std::pair<BMenuItem*, std::function<void()>>> actions;
	const auto add = [&](const std::string& label, std::function<void()> action) {
		BMenuItem* item = new BMenuItem(label.c_str(), nullptr);
		menu.AddItem(item);
		actions.emplace_back(item, std::move(action));
	};
	const auto addTemplate = [&](const std::string& label, std::string (*sqlFor)(std::string_view)) {
		add(label, [this, schema = node->schema, sqlFor] { AddTab(sqlFor(schema), schema); });
	};
	const auto addCreateTable = [&] {
		add("Create table…", [this, schema = node->schema] { OpenDesigner(schema, std::nullopt); });
		addTemplate("Create table with SQL…", ObjectTemplates::Table);
	};
	const auto addCopyName = [&] {
		add("Copy name", [name = node->name] { CopyToClipboard(SqlIdentifier::QuoteIfNeeded(name)); });
	};
	const auto addReload = [&] {
		add("Refresh", [this, id = node->id] {
			if (NavigatorNode* found = fNavigator->Tree().Find(id))
				fNavigator->Tree().Reload(*found);
			fNavigator->UpdateRows();
		});
	};

	if (node == nullptr) {
		add("Create schema…", [this] { CreateSchema(); });
		add("Refresh all", [this] { RefreshNavigator(); });
	} else {
		switch (node->kind) {
			case Kind::Schema:
				add("Set as default schema", [this, name = node->name] { SetDefaultSchema(name); });
				add("New SQL tab for this schema", [this, name = node->name] { AddTab("", name); });
				menu.AddSeparatorItem();
				addCreateTable();
				addCopyName();
				addReload();
				menu.AddSeparatorItem();
				add("Create schema…", [this] { CreateSchema(); });
				add("Drop schema…", [this, node] { DropObject(*node); });
				break;

			case Kind::TablesFolder:
				addCreateTable();
				addReload();
				break;
			case Kind::ViewsFolder:
				addTemplate("Create view…", ObjectTemplates::View);
				addReload();
				break;
			case Kind::ProceduresFolder:
				addTemplate("Create procedure…", ObjectTemplates::Procedure);
				addReload();
				break;
			case Kind::FunctionsFolder:
				addTemplate("Create function…", ObjectTemplates::Function);
				addReload();
				break;
			case Kind::EventsFolder:
				addTemplate("Create event…", ObjectTemplates::Event);
				addReload();
				break;
			case Kind::TriggersFolder:
				addReload();
				break;

			case Kind::Table:
			case Kind::View:
				add("Select rows", [this, node] { ShowRows(node->schema, node->name); });
				add("Copy SELECT statement", [node] {
					CopyToClipboard("SELECT * FROM " + SqlIdentifier::Qualified(node->schema, node->name) + ";");
				});
				add("Show definition", [this, node] { ShowDefinition(*node); });
				addCopyName();
				addReload();
				menu.AddSeparatorItem();
				if (node->kind == Kind::Table) {
					add("Alter table…", [this, node] { OpenDesigner(node->schema, node->name); });
					add("Truncate table…", [this, node] { TruncateTable(*node); });
				}
				add(node->kind == Kind::Table ? "Drop table…" : "Drop view…", [this, node] { DropObject(*node); });
				break;

			case Kind::Column:
				addCopyName();
				break;

			default:
				add("Show definition", [this, node] { ShowDefinition(*node); });
				addCopyName();
				menu.AddSeparatorItem();
				add("Drop…", [this, node] { DropObject(*node); });
				break;
		}
	}

	const BMenuItem* chosen = menu.Go(screenWhere);
	for (const auto& [item, action] : actions) {
		if (item == chosen)
			action();
	}
}

} // namespace spyhop
