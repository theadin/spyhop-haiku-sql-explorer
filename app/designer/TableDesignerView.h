#pragma once

#include <GroupView.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/workspace/LogViews.h"
#include "app/workspace/WorkspaceDocument.h"
#include "core/designer/TableDesign.h"
#include "core/designer/TableReader.h"

class BButton;
class BMenu;
class BMenuField;
class BOutlineListView;
class BStringView;
class BTextControl;

namespace spyhop {

class EditTable;
class LoadingPanel;
class ServerConnection;
class SqlEditor;
class TabPanel;
class TaskQueue;

// The tab in which a table is made or changed: its columns, indexes, foreign keys, triggers and options. Nothing reaches the
// server before the user has seen the SQL and agreed.
class TableDesignerView : public BGroupView, public WorkspaceDocument {
public:
	// Without a table name it starts a new table
	TableDesignerView(const std::shared_ptr<ServerConnection>& connection, const std::string& schema,
		const std::optional<std::string>& table);

	// ---- What the owner reacts to; all are optional ----

	std::function<void()> onTitleChanged;
	std::function<void(const OutputView::Entry& entry)> onOutput;

	// The table was created or changed on the server
	std::function<void()> onApplied;

	// ---- The table ----

	const std::string& Schema() const { return fSchema; }

	// Empty while the table is not on the server
	const std::optional<std::string>& TableName() const { return fTableName; }
	const TableDesign& Design() const { return fDesign; }

	// Waiting for the server
	bool IsBusy() const { return fIsBusy; }
	bool HasChanges() const { return !fIsBusy && fIsLoaded && fDesign.HasChanges(); }

	// ---- Commands ----

	void AddColumn();
	void DeleteColumn();
	// -1 is up, 1 is down
	void MoveColumn(int step);
	void AddIndex();
	void DeleteIndex();
	void AddForeignKey();
	void DeleteForeignKey();
	void AddTrigger(const std::string& timing, const std::string& event);
	void DeleteTrigger();
	void Preview();
	void Revert();
	void Apply();

	std::string Title() const override;
	bool HasUnappliedChanges() const override { return HasChanges(); }
	std::string ToolTipText() const override;
	void AskToClose(std::function<void()> close) override;

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

	// ---- For the tests ----

	EditTable* Columns() const { return fColumns; }
	EditTable* Indexes() const { return fIndexes; }
	EditTable* ForeignKeys() const { return fForeignKeys; }
	SqlEditor* TriggerEditor() const { return fTriggerEditor; }
	TabPanel* Pages() const { return fPages; }
	LoadingPanel* Loading() const { return fLoading; }
	void SelectTrigger(int trigger);

private:
	// What is read from the server before anything can be edited
	struct ServerData {
		std::vector<std::string> engines;
		std::vector<CollationInfo> collations;
		std::vector<std::string> tables;
		std::optional<TableDefinition> table;
	};

	void MakeColumns();
	void MakeIndexes();
	void MakeForeignKeys();
	BView* MakePage(const std::vector<BButton*>& buttons, const char* hint, BView* content);

	// The table is the first one of these names that exists. Without names the design starts empty.
	void Load(const std::vector<std::string>& names);
	void Loaded(ServerData data);
	void ShowDesign();
	void ShowOptions();
	void ShowCounts();
	void ShowTriggers();
	void ShowTrigger();
	// The status is also shown on the covered pages while it is busy
	void SetBusy(bool isBusy, const std::string& status);

	// Takes over what is still in the controls. False when a cell has a text that cannot be used.
	bool ReadControls();
	void ReadTrigger();
	std::optional<std::vector<std::string>> StatementsToRun(const char* title);
	void ChangesDone(const std::vector<std::string>& statements, const std::string& newName, bigtime_t duration,
		size_t doneCount, const std::optional<std::string>& error);

	const std::shared_ptr<ServerConnection> fConnection;
	const std::string fSchema;
	std::optional<std::string> fTableName;
	std::shared_ptr<TaskQueue> fTasks;
	TableDesign fDesign;
	ServerData fServer;
	bool fIsBusy = false;
	bool fIsLoaded = false;

	// The names to look for when the table is read again
	std::vector<std::string> fNames;

	// The group of each trigger in the list: timing and event. It stays while the statement cannot be read.
	std::vector<std::string> fTriggerGroups;
	// The trigger in the editor, or -1
	int fShownTrigger = -1;
	bool fIsShowingTriggers = false;

	BTextControl* fNameBox;
	BMenu* fEngineMenu;
	BMenu* fCharsetMenu;
	BMenu* fCollationMenu;
	BMenuField* fEngineField;
	BMenuField* fCharsetField;
	BMenuField* fCollationField;
	BTextControl* fCommentBox;
	BTextControl* fAutoIncrementBox;
	TabPanel* fPages;

	// Covers the pages while the server is busy
	LoadingPanel* fLoading;
	EditTable* fColumns;
	EditTable* fIndexes;
	EditTable* fForeignKeys;
	BOutlineListView* fTriggerList;
	SqlEditor* fTriggerEditor;
	BStringView* fStatus;
	BButton* fPreviewButton;
	BButton* fRevertButton;
	BButton* fApplyButton;
	std::vector<BButton*> fEditButtons;
};

} // namespace spyhop
