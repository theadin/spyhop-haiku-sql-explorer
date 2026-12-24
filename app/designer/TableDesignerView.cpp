#include "app/designer/TableDesignerView.h"

#include <Button.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <OutlineListView.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <SplitView.h>
#include <StringItem.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>

#include <algorithm>
#include <charconv>

#include "app/connection/ServerConnection.h"
#include "app/editor/SqlEditor.h"
#include "app/grid/EditTable.h"
#include "app/support/LoadingPanel.h"
#include "app/support/Question.h"
#include "app/support/TabPanel.h"
#include "app/support/TaskQueue.h"
#include "app/workspace/SqlTextWindow.h"
#include "core/designer/TableDdl.h"
#include "core/designer/TriggerStatement.h"
#include "core/sql/SqlKeywords.h"
#include "core/sql/SqlStatementSplitter.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

using Column = EditTable::Column;
using Choice = EditTable::Choice;

constexpr uint32 kMessageOption = 'dopt';
constexpr uint32 kMessageEngine = 'deng';
constexpr uint32 kMessageCharset = 'dchs';
constexpr uint32 kMessageCollation = 'dcol';
constexpr uint32 kMessageAddColumn = 'dcad';
constexpr uint32 kMessageDeleteColumn = 'dcdl';
constexpr uint32 kMessageColumnUp = 'dcup';
constexpr uint32 kMessageColumnDown = 'dcdn';
constexpr uint32 kMessageAddIndex = 'diad';
constexpr uint32 kMessageDeleteIndex = 'didl';
constexpr uint32 kMessageAddForeignKey = 'dfad';
constexpr uint32 kMessageDeleteForeignKey = 'dfdl';
constexpr uint32 kMessageAddTrigger = 'dtad';
constexpr uint32 kMessageDeleteTrigger = 'dtdl';
constexpr uint32 kMessageTriggerSelected = 'dtsl';
constexpr uint32 kMessagePreview = 'dprv';
constexpr uint32 kMessageRevert = 'drev';
constexpr uint32 kMessageApply = 'dapl';

// With more tables than this a menu is of no use
constexpr size_t kMaxTablesInMenu = 200;

enum PageIndex {
	kColumnsPage,
	kIndexesPage,
	kForeignKeysPage,
	kTriggersPage
};

enum ColumnCell {
	kColumnName,
	kDataType,
	kPrimaryKey,
	kNotNull,
	kAutoIncrement,
	kUnsigned,
	kZerofill,
	kDefault,
	kOnUpdate,
	kGenerated,
	kStored,
	kComment
};

enum IndexCell {
	kIndexName,
	kIndexKind,
	kIndexColumns
};

enum ForeignKeyCell {
	kKeyName,
	kKeyColumns,
	kReferencedSchema,
	kReferencedTable,
	kReferencedColumns,
	kKeyOnUpdate,
	kKeyOnDelete
};

const char* const kIndexKinds[] = { "INDEX", "UNIQUE", "FULLTEXT", "SPATIAL" };


// A trigger in the list, or a group when the number is -1
class TriggerItem : public BStringItem {
public:
	TriggerItem(const std::string& label, int trigger, const std::string& group)
		:
		BStringItem(label.c_str(), trigger < 0 ? 0 : 1),
		trigger(trigger),
		group(group)
	{
	}

	const int trigger;
	const std::string group;
};


// The data types with what they need to be complete
const std::vector<std::string>&
DataTypes()
{
	static const std::vector<std::string> types = [] {
		std::vector<std::string> texts;
		for (const std::string& word : SqlKeywords::DataTypes()) {
			std::string type = Ascii::ToLower(word);
			if (type == "varchar" || type == "varbinary")
				type += "(255)";
			else if (type == "decimal")
				type += "(10,2)";
			else if (type == "enum" || type == "set")
				type += "('a','b')";
			texts.push_back(type);
		}
		return texts;
	}();
	return types;
}


std::vector<Choice>
Choices(const std::vector<std::string>& labels, const std::string& current)
{
	std::vector<Choice> choices;
	for (const std::string& label : labels)
		choices.push_back({ label, Ascii::EqualsIgnoreCase(label, current) });
	return choices;
}


void
FillMenu(BMenu* menu, uint32 what, const std::vector<std::string>& labels, const std::string& current, BHandler* target)
{
	menu->RemoveItems(0, menu->CountItems(), true);
	std::vector<std::string> shown = labels;

	// What the table has is there in any case
	if (!current.empty() && std::none_of(labels.begin(), labels.end(),
			[&](const std::string& label) { return Ascii::EqualsIgnoreCase(label, current); })) {
		shown.insert(shown.begin(), current);
	}
	for (const std::string& label : shown) {
		BMessage* message = new BMessage(what);
		message->AddString("value", label.c_str());
		BMenuItem* item = new BMenuItem(label.c_str(), message);
		menu->AddItem(item);
		if (Ascii::EqualsIgnoreCase(label, current))
			item->SetMarked(true);
	}
	menu->SetTargetForItems(target);
}


std::string
GroupName(const std::string& timing, const std::string& event)
{
	return timing + " " + event;
}

} // namespace


TableDesignerView::TableDesignerView(const std::shared_ptr<ServerConnection>& connection, const std::string& schema,
	const std::optional<std::string>& table)
	:
	BGroupView("table designer", B_VERTICAL, 4),
	fConnection(connection),
	fSchema(schema),
	fTableName(table),
	fDesign(TableDesign::ForNew({ schema })),
	fNameBox(new BTextControl("table name", "Table name:", table.value_or("").c_str(), new BMessage(kMessageOption))),
	fEngineMenu(new BPopUpMenu("")),
	fCharsetMenu(new BPopUpMenu("")),
	fCollationMenu(new BPopUpMenu("")),
	fEngineField(new BMenuField("engine", "Engine:", fEngineMenu)),
	fCharsetField(new BMenuField("charset", "Charset:", fCharsetMenu)),
	fCollationField(new BMenuField("collation", "Collation:", fCollationMenu)),
	fCommentBox(new BTextControl("comment", "Comment:", "", new BMessage(kMessageOption))),
	fAutoIncrementBox(new BTextControl("auto increment", "Auto-increment:", "", new BMessage(kMessageOption))),
	fPages(new TabPanel("designer pages")),
	fLoading(new LoadingPanel(fPages)),
	fTriggerList(new BOutlineListView("trigger list")),
	fTriggerEditor(new SqlEditor("trigger")),
	fStatus(new BStringView("status", "")),
	fPreviewButton(new BButton("preview", "Preview SQL…", new BMessage(kMessagePreview))),
	fRevertButton(new BButton("revert", "Revert", new BMessage(kMessageRevert))),
	fApplyButton(new BButton("apply", "Apply…", new BMessage(kMessageApply)))
{
	// The options
	for (int32 character = B_SPACE; character < 128; character++) {
		if (character < '0' || character > '9')
			fAutoIncrementBox->TextView()->DisallowChar(character);
	}
	fAutoIncrementBox->SetToolTip("The next number the server gives out");
	fCharsetField->SetToolTip("For columns that are added later. The columns that are there keep theirs.");
	for (BTextControl* box : { fNameBox, fCommentBox, fAutoIncrementBox })
		box->SetModificationMessage(new BMessage(kMessageOption));

	// The pages
	MakeColumns();
	MakeIndexes();
	MakeForeignKeys();
	const auto button = [](const char* label, uint32 what) { return new BButton(label, label, new BMessage(what)); };
	fPages->AddTab(MakePage({ button("Add column", kMessageAddColumn), button("Delete column", kMessageDeleteColumn),
		button("Up", kMessageColumnUp), button("Down", kMessageColumnDown) },
		"PK primary key · NN not null · AI auto increment · UN unsigned · ZF zero fill", fColumns), "Columns", false);
	fPages->AddTab(MakePage({ button("Add index", kMessageAddIndex), button("Delete index", kMessageDeleteIndex) },
		"A new index is for the selected column. The primary key is set on the Columns page.", fIndexes), "Indexes", false);
	fPages->AddTab(MakePage({ button("Add foreign key", kMessageAddForeignKey),
		button("Delete foreign key", kMessageDeleteForeignKey) },
		"The schema can stay empty for a table in the same schema.", fForeignKeys), "Foreign keys", false);

	BSplitView* triggers = new BSplitView(B_HORIZONTAL, 5);
	BScrollView* triggerScroller = new BScrollView("trigger scroller", fTriggerList, 0, false, true);
	triggerScroller->SetExplicitMinSize(BSize(150, 60));
	fTriggerEditor->SetExplicitMinSize(BSize(200, 60));
	triggers->AddChild(triggerScroller, 1);
	triggers->AddChild(fTriggerEditor, 3);
	fPages->AddTab(MakePage({ button("Add trigger", kMessageAddTrigger), button("Delete trigger", kMessageDeleteTrigger) },
		"Select a group to add a trigger to it. A changed trigger is dropped and created again.", triggers), "Triggers", false);
	fTriggerEditor->onModified = [this] {
		ReadTrigger();

		// Its name or its group may be another one now
		if (fShownTrigger >= 0)
			ShowTriggers();
	};

	for (BView* view : { static_cast<BView*>(fEngineField), static_cast<BView*>(fCharsetField),
			static_cast<BView*>(fCollationField) }) {
		view->SetExplicitMinSize(BSize(80, B_SIZE_UNSET));
	}
	fStatus->SetExplicitMinSize(BSize(20, B_SIZE_UNSET));
	fStatus->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	BLayoutBuilder::Group<>(this, B_VERTICAL, 4)
		.SetInsets(6)
		.AddGrid(B_USE_SMALL_SPACING, 4)
			.Add(fNameBox->CreateLabelLayoutItem(), 0, 0)
			.Add(fNameBox->CreateTextViewLayoutItem(), 1, 0)
			.Add(fEngineField->CreateLabelLayoutItem(), 2, 0)
			.Add(fEngineField->CreateMenuBarLayoutItem(), 3, 0)
			.Add(fAutoIncrementBox->CreateLabelLayoutItem(), 4, 0)
			.Add(fAutoIncrementBox->CreateTextViewLayoutItem(), 5, 0)
			.Add(fCommentBox->CreateLabelLayoutItem(), 0, 1)
			.Add(fCommentBox->CreateTextViewLayoutItem(), 1, 1)
			.Add(fCharsetField->CreateLabelLayoutItem(), 2, 1)
			.Add(fCharsetField->CreateMenuBarLayoutItem(), 3, 1)
			.Add(fCollationField->CreateLabelLayoutItem(), 4, 1)
			.Add(fCollationField->CreateMenuBarLayoutItem(), 5, 1)
		.End()
		.Add(fLoading, 1)
		.AddGroup(B_HORIZONTAL)
			.Add(fStatus, 1)
			.Add(fPreviewButton)
			.Add(fRevertButton)
			.Add(fApplyButton)
		.End();
}


void
TableDesignerView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	if (fTasks != nullptr)
		return;
	fTasks = std::make_shared<TaskQueue>(BMessenger(this));
	for (BTextControl* box : { fNameBox, fCommentBox, fAutoIncrementBox })
		box->SetTarget(this);
	for (BButton* button : { fPreviewButton, fRevertButton, fApplyButton })
		button->SetTarget(this);
	for (BButton* button : fEditButtons)
		button->SetTarget(this);
	fTriggerList->SetTarget(this);
	fTriggerList->SetSelectionMessage(new BMessage(kMessageTriggerSelected));
	fTriggerList->SetInvocationMessage(new BMessage(kMessageAddTrigger));
	Load(fTableName ? std::vector<std::string>{ *fTableName } : std::vector<std::string>());
}


BView*
TableDesignerView::MakePage(const std::vector<BButton*>& buttons, const char* hint, BView* content)
{
	BGroupView* page = new BGroupView(B_VERTICAL, 4);
	BGroupView* bar = new BGroupView(B_HORIZONTAL, 4);
	for (BButton* button : buttons) {
		bar->AddChild(button);
		fEditButtons.push_back(button);
	}
	BStringView* hintView = new BStringView("hint", hint);
	hintView->SetTruncation(B_TRUNCATE_END);
	hintView->SetExplicitMinSize(BSize(20, B_SIZE_UNSET));
	hintView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	bar->AddChild(hintView);
	page->GroupLayout()->SetInsets(0, 4, 0, 0);
	page->AddChild(bar);
	page->GroupLayout()->AddView(content, 10);
	return page;
}


// #pragma mark - The tables


void
TableDesignerView::MakeColumns()
{
	const auto typeChoices = [this](int row) { return Choices(DataTypes(), fDesign.table.columns[row].dataType); };
	constexpr Column::Kind kCheck = Column::Kind::Check;
	constexpr Column::Kind kText = Column::Kind::Text;
	fColumns = new EditTable("columns", {
		{ "Column name", 150 },
		{ "Data type", 140, kText, "Type it, or choose one from the menu", typeChoices },
		{ "PK", 32, kCheck, "Primary key" },
		{ "NN", 32, kCheck, "Not null" },
		{ "AI", 32, kCheck, "Auto increment" },
		{ "UN", 32, kCheck, "Unsigned" },
		{ "ZF", 32, kCheck, "Zero fill" },
		{ "Default", 140, kText, "SQL: 'text', 123, NULL, CURRENT_TIMESTAMP or an expression in parentheses" },
		{ "On update", 130, kText, "SQL, such as CURRENT_TIMESTAMP" },
		{ "Generated as", 150, kText, "An expression that gives the value of the column" },
		{ "Stored", 50, kCheck, "The generated value is stored, and not computed when it is read" },
		{ "Comment", 180 } });

	fColumns->textOf = [this](int row, int cell) -> std::string {
		const ColumnDefinition& column = fDesign.table.columns[row];
		switch (cell) {
			case kColumnName: return column.name;
			case kDataType: return column.dataType;
			case kDefault: return column.defaultValue;
			case kOnUpdate: return column.onUpdate;
			case kGenerated: return column.generatedExpression;
			default: return column.comment;
		}
	};
	fColumns->isChecked = [this](int row, int cell) {
		const ColumnDefinition& column = fDesign.table.columns[row];
		switch (cell) {
			case kPrimaryKey: return column.isPrimaryKey;
			case kNotNull: return column.isNotNull;
			case kAutoIncrement: return column.isAutoIncrement;
			case kUnsigned: return column.HasTypeWord("unsigned");
			case kZerofill: return column.HasTypeWord("zerofill");
			default: return column.isStoredGenerated;
		}
	};
	fColumns->isBold = [this](int row, int cell) { return cell == kColumnName && fDesign.HasPlaceholderName(row); };

	fColumns->onText = [this](int row, int cell, const std::string& text) {
		ColumnDefinition& column = fDesign.table.columns[row];
		switch (cell) {
			case kColumnName: fDesign.RenameColumn(row, std::string(Ascii::Trim(text))); break;
			case kDataType: column.dataType = Ascii::Trim(text); break;
			case kDefault: column.defaultValue = Ascii::Trim(text); break;
			case kOnUpdate: column.onUpdate = Ascii::Trim(text); break;
			case kGenerated: column.generatedExpression = Ascii::Trim(text); break;
			default: column.comment = text; break;
		}
		return true;
	};
	fColumns->onCheck = [this](int row, int cell, bool isChecked) {
		ColumnDefinition& column = fDesign.table.columns[row];
		switch (cell) {
			case kPrimaryKey: fDesign.SetPrimaryKey(row, isChecked); break;
			case kNotNull: column.isNotNull = isChecked; break;
			case kAutoIncrement: column.isAutoIncrement = isChecked; break;
			case kUnsigned: column.SetTypeWord("unsigned", isChecked); break;
			case kZerofill: column.SetTypeWord("zerofill", isChecked); break;
			default: column.isStoredGenerated = isChecked; break;
		}
	};
	fColumns->onChoice = [this](int row, int, int choice) { fDesign.table.columns[row].dataType = DataTypes()[choice]; };
	fColumns->onMove = [this](int row, int gap) { fColumns->Select(fDesign.MoveColumn(row, gap), fColumns->CurrentColumn()); };
}


void
TableDesignerView::MakeIndexes()
{
	const auto kindChoices = [this](int row) {
		return Choices({ std::begin(kIndexKinds), std::end(kIndexKinds) },
			kIndexKinds[static_cast<int>(fDesign.table.indexes[row].kind)]);
	};

	// Choosing a column adds it to the index, or takes it out
	const auto columnChoices = [this](int row) {
		std::vector<Choice> choices;
		const std::vector<IndexDefinition::Part>& parts = fDesign.table.indexes[row].parts;
		for (const ColumnDefinition& column : fDesign.table.columns) {
			choices.push_back({ column.name, std::any_of(parts.begin(), parts.end(),
				[&](const IndexDefinition::Part& part) { return Ascii::EqualsIgnoreCase(part.column, column.name); }) });
		}
		return choices;
	};
	fIndexes = new EditTable("indexes", {
		{ "Index name", 200 },
		{ "Type", 110, Column::Kind::Choice, "", kindChoices },
		{ "Columns", 400, Column::Kind::Text, "Choose them from the menu, or type them: a, b(10), c DESC. The number is how many "
			"characters are in the index.", columnChoices } });

	fIndexes->textOf = [this](int row, int cell) -> std::string {
		const IndexDefinition& index = fDesign.table.indexes[row];
		return cell == kIndexName ? index.name : cell == kIndexKind ? kIndexKinds[static_cast<int>(index.kind)]
			: IndexDefinition::PartsText(index.parts);
	};
	fIndexes->onText = [this](int row, int cell, const std::string& text) {
		IndexDefinition& index = fDesign.table.indexes[row];
		if (cell == kIndexName) {
			index.name = Ascii::Trim(text);
			return true;
		}
		const std::optional<std::vector<IndexDefinition::Part>> parts = IndexDefinition::ReadParts(text);
		if (!parts) {
			Question::Warn("Index Columns", "\"" + text + "\" is not a list of columns. Write it like this: a, b(10), c DESC. Names "
				"with blanks need backticks.");
			return false;
		}
		index.parts = *parts;
		return true;
	};
	fIndexes->onChoice = [this](int row, int cell, int choice) {
		IndexDefinition& index = fDesign.table.indexes[row];
		if (cell == kIndexKind)
			index.kind = static_cast<IndexDefinition::Kind>(choice);
		else
			TableDesign::Toggle(index.parts, fDesign.table.columns[choice].name);
	};
}


void
TableDesignerView::MakeForeignKeys()
{
	const auto columnChoices = [this](int row) {
		std::vector<Choice> choices;
		const std::vector<std::string>& names = fDesign.table.foreignKeys[row].columns;
		for (const ColumnDefinition& column : fDesign.table.columns) {
			choices.push_back({ column.name, std::any_of(names.begin(), names.end(),
				[&](const std::string& name) { return Ascii::EqualsIgnoreCase(name, column.name); }) });
		}
		return choices;
	};
	const auto tableChoices = [this](int row) {
		const ForeignKeyDefinition& key = fDesign.table.foreignKeys[row];
		const bool isOwnSchema = key.referencedSchema.empty() || Ascii::EqualsIgnoreCase(key.referencedSchema, fSchema);
		return isOwnSchema && fServer.tables.size() <= kMaxTablesInMenu
			? Choices(fServer.tables, key.referencedTable) : std::vector<Choice>();
	};
	const auto updateChoices
		= [this](int row) { return Choices(ForeignKeyDefinition::Actions(), fDesign.table.foreignKeys[row].onUpdate); };
	const auto deleteChoices
		= [this](int row) { return Choices(ForeignKeyDefinition::Actions(), fDesign.table.foreignKeys[row].onDelete); };
	constexpr Column::Kind kText = Column::Kind::Text;
	constexpr Column::Kind kChoice = Column::Kind::Choice;
	fForeignKeys = new EditTable("foreign keys", {
		{ "Name", 160 },
		{ "Columns", 150, kText, "The columns of this table, in the order of those they refer to", columnChoices },
		{ "Schema", 100, kText, "Empty for the schema of this table" },
		{ "Refers to table", 150, kText, "", tableChoices },
		{ "Refers to columns", 150 },
		{ "On update", 110, kChoice, "What happens here when a row of the other table gets another key", updateChoices },
		{ "On delete", 110, kChoice, "What happens here when a row of the other table is deleted", deleteChoices } });

	fForeignKeys->textOf = [this](int row, int cell) -> std::string {
		const ForeignKeyDefinition& key = fDesign.table.foreignKeys[row];
		switch (cell) {
			case kKeyName: return key.name;
			case kKeyColumns: return ForeignKeyDefinition::NamesText(key.columns);
			case kReferencedSchema: return key.referencedSchema;
			case kReferencedTable: return key.referencedTable;
			case kReferencedColumns: return ForeignKeyDefinition::NamesText(key.referencedColumns);
			case kKeyOnUpdate: return key.onUpdate;
			default: return key.onDelete;
		}
	};
	fForeignKeys->onText = [this](int row, int cell, const std::string& text) {
		ForeignKeyDefinition& key = fDesign.table.foreignKeys[row];
		if (cell == kKeyColumns || cell == kReferencedColumns) {
			const std::optional<std::vector<std::string>> names = ForeignKeyDefinition::ReadNames(text);
			if (!names) {
				Question::Warn("Foreign Key Columns", "\"" + text + "\" is not a list of columns. Write it like this: a, b. Names with "
					"blanks need backticks.");
				return false;
			}
			(cell == kKeyColumns ? key.columns : key.referencedColumns) = *names;
			return true;
		}
		(cell == kKeyName ? key.name : cell == kReferencedSchema ? key.referencedSchema : key.referencedTable) = Ascii::Trim(text);
		return true;
	};
	fForeignKeys->onChoice = [this](int row, int cell, int choice) {
		ForeignKeyDefinition& key = fDesign.table.foreignKeys[row];
		if (cell == kKeyColumns)
			TableDesign::Toggle(key.columns, fDesign.table.columns[choice].name);
		else if (cell == kReferencedTable)
			key.referencedTable = fServer.tables[choice];
		else
			(cell == kKeyOnUpdate ? key.onUpdate : key.onDelete) = ForeignKeyDefinition::Actions()[choice];
	};
}


// #pragma mark - Reading the table


void
TableDesignerView::Load(const std::vector<std::string>& names)
{
	fNames = names;
	SetBusy(true, "Reading from the server…");
	fConnection->Ask<ServerData>(fTasks,
		[connection = fConnection, schema = fSchema, names](MetadataService& metadata) {
			QuerySource& source = connection->Source();
			ServerData data;
			data.engines = TableReader::ReadEngines(source);
			data.collations = TableReader::ReadCollations(source);
			for (const TableInfo& table : metadata.GetTables(schema)) {
				if (!table.isView)
					data.tables.push_back(table.name);
			}

			// The table can have its old or its new name after a change that did not work
			for (size_t i = 0; i < names.size() && !data.table; i++) {
				try {
					data.table = TableReader::ReadTable(source, schema, names[i], connection->IsMariaDb());
				} catch (const DesignError&) {
					if (i + 1 == names.size())
						throw;
				}
			}
			return data;
		},
		[this](ServerData data) { Loaded(std::move(data)); },
		[this](const std::string& error) {
			SetBusy(false, "The table could not be read.");
			Question::Warn(Title(), error);
		});
}


void
TableDesignerView::Loaded(ServerData data)
{
	fServer = std::move(data);
	if (fServer.table) {
		fTableName = fServer.table->name;
		fDesign = TableDesign::ForExisting(*fServer.table);
	} else {
		// What a new table starts with
		fTableName.reset();
		TableDefinition start{ fSchema };
		start.isMariaDb = fConnection->IsMariaDb();
		start.engine = "InnoDB";
		start.charset = "utf8mb4";
		for (const CollationInfo& collation : fServer.collations) {
			if (collation.isDefault && collation.charset == start.charset)
				start.collation = collation.name;
		}
		fDesign = TableDesign::ForNew(start);
	}
	fIsLoaded = true;
	fShownTrigger = -1;
	fTriggerGroups.clear();
	ShowDesign();

	// These cannot be edited here
	const size_t hidden = fDesign.table.expressionIndexes.size();
	SetBusy(false, hidden == 0 ? "" : std::to_string(hidden) + " index(es) on expressions are not shown. They stay as they are.");
	if (onTitleChanged)
		onTitleChanged();
	if (!fServer.table)
		fNameBox->MakeFocus();
}


void
TableDesignerView::ShowDesign()
{
	ShowOptions();
	fColumns->SetRowCount(static_cast<int>(fDesign.table.columns.size()));
	fIndexes->SetRowCount(static_cast<int>(fDesign.table.indexes.size()));
	fForeignKeys->SetRowCount(static_cast<int>(fDesign.table.foreignKeys.size()));
	for (EditTable* table : { fColumns, fIndexes, fForeignKeys })
		table->Select(table->RowCount() > 0 ? 0 : -1, 0);
	ShowTriggers();
	ShowTrigger();
	ShowCounts();
}


void
TableDesignerView::ShowOptions()
{
	const TableDefinition& table = fDesign.table;
	fNameBox->SetText(table.name.c_str());
	fCommentBox->SetText(table.comment.c_str());
	fAutoIncrementBox->SetText(table.autoIncrement ? std::to_string(*table.autoIncrement).c_str() : "");

	std::vector<std::string> charsets;
	std::vector<std::string> collations;
	for (const CollationInfo& collation : fServer.collations) {
		if (charsets.empty() || charsets.back() != collation.charset)
			charsets.push_back(collation.charset);
		if (collation.charset == table.charset)
			collations.push_back(collation.name);
	}
	FillMenu(fEngineMenu, kMessageEngine, fServer.engines, table.engine, this);
	FillMenu(fCharsetMenu, kMessageCharset, charsets, table.charset, this);
	FillMenu(fCollationMenu, kMessageCollation, collations, table.collation, this);
}


void
TableDesignerView::ShowCounts()
{
	const auto show = [this](int page, const char* label, size_t count) {
		fPages->SetLabel(page, std::string(label) + " (" + std::to_string(count) + ")");
	};
	show(kColumnsPage, "Columns", fDesign.table.columns.size());
	show(kIndexesPage, "Indexes", fDesign.table.indexes.size());
	show(kForeignKeysPage, "Foreign keys", fDesign.table.foreignKeys.size());
	show(kTriggersPage, "Triggers", fDesign.table.triggers.size());
}


void
TableDesignerView::SetBusy(bool isBusy, const std::string& status)
{
	fIsBusy = isBusy;
	fStatus->SetText(status.c_str());
	const bool isEditable = !isBusy && fIsLoaded;
	for (BButton* button : fEditButtons)
		button->SetEnabled(isEditable);
	for (EditTable* table : { fColumns, fIndexes, fForeignKeys })
		table->SetEditable(isEditable);
	for (BTextControl* box : { fNameBox, fCommentBox, fAutoIncrementBox })
		box->SetEnabled(isEditable);
	for (BMenuField* field : { fEngineField, fCharsetField, fCollationField })
		field->SetEnabled(isEditable);
	fTriggerEditor->SendMessage(SCI_SETREADONLY, !isEditable || fShownTrigger < 0);
	fPreviewButton->SetEnabled(isEditable);
	fApplyButton->SetEnabled(isEditable);
	fRevertButton->SetEnabled(!isBusy);
	isBusy ? fLoading->Begin(status) : fLoading->End();
}


// #pragma mark - Columns, indexes and foreign keys


void
TableDesignerView::AddColumn()
{
	if (!ReadControls())
		return;
	const int row = fDesign.AddColumn(fColumns->Row());
	fColumns->SetRowCount(static_cast<int>(fDesign.table.columns.size()));
	ShowCounts();

	// The name is the first thing to type
	fColumns->BeginEdit(row, kColumnName);
}


void
TableDesignerView::DeleteColumn()
{
	const int row = fColumns->Row();
	if (row < 0 || !ReadControls())
		return;
	if (const std::optional<std::string> reason = fDesign.DeleteColumn(row)) {
		Question::Warn("Delete Column", *reason);
		return;
	}
	fColumns->SetRowCount(static_cast<int>(fDesign.table.columns.size()));
	ShowCounts();
}


void
TableDesignerView::MoveColumn(int step)
{
	const int row = fColumns->Row();
	if (row >= 0 && ReadControls())
		fColumns->Select(fDesign.MoveColumn(row, step < 0 ? row - 1 : row + 2), fColumns->CurrentColumn());
}


void
TableDesignerView::AddIndex()
{
	if (!ReadControls())
		return;
	const int row = fDesign.AddIndex(fColumns->Row());
	fIndexes->SetRowCount(static_cast<int>(fDesign.table.indexes.size()));
	fIndexes->Select(row, kIndexName);
	ShowCounts();
}


void
TableDesignerView::DeleteIndex()
{
	const int row = fIndexes->Row();
	if (row < 0)
		return;
	fIndexes->CancelEdit();
	fDesign.table.indexes.erase(fDesign.table.indexes.begin() + row);
	fIndexes->SetRowCount(static_cast<int>(fDesign.table.indexes.size()));
	ShowCounts();
}


void
TableDesignerView::AddForeignKey()
{
	if (!ReadControls())
		return;
	const int row = fDesign.AddForeignKey(fColumns->Row());
	fForeignKeys->SetRowCount(static_cast<int>(fDesign.table.foreignKeys.size()));
	fForeignKeys->Select(row, kReferencedTable);
	ShowCounts();
}


void
TableDesignerView::DeleteForeignKey()
{
	const int row = fForeignKeys->Row();
	if (row < 0)
		return;
	fForeignKeys->CancelEdit();
	fDesign.table.foreignKeys.erase(fDesign.table.foreignKeys.begin() + row);
	fForeignKeys->SetRowCount(static_cast<int>(fDesign.table.foreignKeys.size()));
	ShowCounts();
}


// #pragma mark - Triggers


void
TableDesignerView::ShowTriggers()
{
	// A trigger is in the group its statement says. One that cannot be read stays where it was.
	const std::vector<TriggerDefinition>& triggers = fDesign.table.triggers;
	std::vector<std::string> groups = fTriggerGroups;
	groups.resize(triggers.size(), GroupName(TriggerStatement::Timings()[0], TriggerStatement::Events()[0]));
	std::vector<std::string> labels;
	for (size_t i = 0; i < triggers.size(); i++) {
		if (const std::optional<TriggerHeader> header = TriggerStatement::Read(triggers[i].sql))
			groups[i] = GroupName(header->timing, header->event);
		labels.push_back(triggers[i].Name());
	}

	// While the user types, the list is only made again when it changes
	bool isSame = fTriggerList->FullListCountItems() > 0 && groups == fTriggerGroups;
	size_t shownCount = 0;
	for (int32 i = 0; i < fTriggerList->FullListCountItems() && isSame; i++) {
		const TriggerItem* item = static_cast<TriggerItem*>(fTriggerList->FullListItemAt(i));
		if (item->trigger < 0)
			continue;
		shownCount++;
		isSame = item->trigger < static_cast<int>(labels.size()) && labels[item->trigger] == item->Text();
	}
	fTriggerGroups = groups;
	if (isSame && shownCount == triggers.size())
		return;

	// The selected group or trigger stays selected
	const TriggerItem* selected = static_cast<TriggerItem*>(fTriggerList->ItemAt(fTriggerList->CurrentSelection()));
	const std::string selectedGroup = selected != nullptr ? selected->group : "";
	fIsShowingTriggers = true;
	std::vector<BListItem*> old;
	for (int32 i = 0; i < fTriggerList->FullListCountItems(); i++)
		old.push_back(fTriggerList->FullListItemAt(i));
	fTriggerList->MakeEmpty();
	for (BListItem* item : old)
		delete item;

	BListItem* toSelect = nullptr;
	for (const std::string& event : TriggerStatement::Events()) {
		for (const std::string& timing : TriggerStatement::Timings()) {
			const std::string group = GroupName(timing, event);
			TriggerItem* groupItem = new TriggerItem(group, -1, group);
			fTriggerList->AddItem(groupItem);
			if (fShownTrigger < 0 && group == selectedGroup)
				toSelect = groupItem;
			for (size_t i = 0; i < triggers.size(); i++) {
				if (groups[i] != group)
					continue;
				TriggerItem* item = new TriggerItem(labels[i], static_cast<int>(i), group);
				fTriggerList->AddItem(item);
				if (static_cast<int>(i) == fShownTrigger)
					toSelect = item;
			}
		}
	}
	if (toSelect != nullptr)
		fTriggerList->Select(fTriggerList->IndexOf(toSelect));
	fIsShowingTriggers = false;
}


void
TableDesignerView::ShowTrigger()
{
	const bool hasTrigger = fShownTrigger >= 0;
	fTriggerEditor->SetSql(hasTrigger ? fDesign.table.triggers[fShownTrigger].sql : "");
	fTriggerEditor->SendMessage(SCI_SETREADONLY, !hasTrigger || fIsBusy);
}


void
TableDesignerView::ReadTrigger()
{
	// The editor tells about changes a moment later, when another trigger can be shown already
	if (fShownTrigger >= 0)
		fDesign.table.triggers[fShownTrigger].sql = fTriggerEditor->Text();
}


void
TableDesignerView::SelectTrigger(int trigger)
{
	for (int32 i = 0; i < fTriggerList->CountItems(); i++) {
		if (static_cast<TriggerItem*>(fTriggerList->ItemAt(i))->trigger == trigger)
			fTriggerList->Select(i);
	}
	ReadTrigger();
	fShownTrigger = trigger;
	ShowTrigger();
}


void
TableDesignerView::AddTrigger(const std::string& timing, const std::string& event)
{
	if (!ReadControls())
		return;
	const int trigger = fDesign.AddTrigger(timing, event);
	ShowTriggers();
	SelectTrigger(trigger);
	ShowCounts();
	fTriggerEditor->MakeFocus();
}


void
TableDesignerView::DeleteTrigger()
{
	if (fShownTrigger < 0)
		return;
	fDesign.table.triggers.erase(fDesign.table.triggers.begin() + fShownTrigger);
	fTriggerGroups.erase(fTriggerGroups.begin() + fShownTrigger);
	fShownTrigger = -1;
	ShowTriggers();
	ShowTrigger();
	ShowCounts();
}


// #pragma mark - Applying


bool
TableDesignerView::ReadControls()
{
	if (!fIsLoaded || fIsBusy)
		return false;
	for (EditTable* table : { fColumns, fIndexes, fForeignKeys }) {
		if (!table->EndEdit())
			return false;
	}
	ReadTrigger();
	fDesign.table.name = Ascii::Trim(fNameBox->Text());
	fDesign.table.comment = fCommentBox->Text();
	const std::string number = fAutoIncrementBox->Text();
	int64_t value = 0;
	if (std::from_chars(number.data(), number.data() + number.size(), value).ec == std::errc())
		fDesign.table.autoIncrement = value;
	else
		fDesign.table.autoIncrement.reset();
	return true;
}


std::optional<std::vector<std::string>>
TableDesignerView::StatementsToRun(const char* title)
{
	if (!ReadControls())
		return std::nullopt;
	try {
		return fDesign.Statements();
	} catch (const DesignError& error) {
		Question::Warn(title, error.what());
		return std::nullopt;
	}
}


void
TableDesignerView::Preview()
{
	const std::optional<std::vector<std::string>> statements = StatementsToRun("Preview SQL");
	if (statements) {
		(new SqlTextWindow(Window(), "SQL of " + Title(),
			statements->empty() ? "-- No changes." : TableDdl::Script(*statements)))->Show();
	}
}


void
TableDesignerView::Revert()
{
	if (fIsBusy)
		return;
	ReadControls();
	if (HasChanges() && !Question::Confirm("Revert", "Discard all edits" + std::string(fNames.empty() ? "?"
			: " and read the table from the server again?"), "Revert")) {
		return;
	}
	Load(fNames);
}


void
TableDesignerView::Apply()
{
	const char* const title = fDesign.IsNew() ? "Create Table" : "Alter Table";
	const std::optional<std::vector<std::string>> statements = StatementsToRun(title);
	if (!statements)
		return;
	if (statements->empty()) {
		Question::Inform(title, "There are no changes to apply.");
		return;
	}
	const std::optional<std::string> script = ReviewWindow::Edit(Window(), title, fDesign.IsNew()
			? "This creates the table on the server. You can still change the SQL."
			: "This changes the table on the server. It cannot be undone, and a big table can take a while. You can still change the "
				"SQL.",
		TableDdl::Script(*statements), "Apply");

	// The window lets the server's answers through while it is open
	if (!script || fIsBusy)
		return;
	std::vector<std::string> toRun;
	for (const SqlStatement& statement : SqlStatementSplitter::Split(*script))
		toRun.push_back(statement.text);
	if (toRun.empty())
		return;
	SetBusy(true, "Applying the changes…");
	fConnection->RunChanges(fTasks, toRun,
		[this, toRun, newName = fDesign.table.name, start = system_time()](size_t doneCount,
			const std::optional<std::string>& error) {
			ChangesDone(toRun, newName, system_time() - start, doneCount, error);
		});
}


void
TableDesignerView::ChangesDone(const std::vector<std::string>& statements, const std::string& newName, bigtime_t duration,
	size_t doneCount, const std::optional<std::string>& error)
{
	// The output shows what ran. The time is that of all statements together.
	for (size_t i = 0; i < std::min(doneCount + 1, statements.size()) && onOutput; i++) {
		const bool isLast = i == std::min(doneCount + 1, statements.size()) - 1;
		onOutput({ statements[i], i < doneCount ? "Done." : *error,
			isLast ? std::optional<Seconds>(duration / 1000000.0) : std::nullopt, i >= doneCount });
	}

	// The user may have changed the name in the script, so the old one is tried too
	std::vector<std::string> names;
	if (doneCount > 0 || !fTableName)
		names.push_back(newName);
	if (fTableName && *fTableName != newName)
		names.push_back(*fTableName);
	if (fTableName && names.empty())
		names.push_back(*fTableName);
	if (doneCount > 0 && onApplied)
		onApplied();
	if (!error) {
		Load(names);
		return;
	}

	// The edits stay, so the user can put right what was wrong
	if (doneCount > 0)
		fNames = names;
	SetBusy(false, "The changes were not applied completely.");
	std::string text = *error;
	if (doneCount > 0) {
		text += "\n\n" + std::to_string(doneCount) + " of " + std::to_string(statements.size())
			+ " statements had been run before that, and their changes are on the server. Your edits are still here; press Revert to "
				"see the table as it is now.";
	}
	Question::Warn(fDesign.IsNew() ? "Create Table" : "Alter Table", text);
}


// #pragma mark - The tab


std::string
TableDesignerView::Title() const
{
	return fTableName ? *fTableName + " (design)" : "New table";
}


std::string
TableDesignerView::ToolTipText() const
{
	return fSchema + (fTableName ? "." + *fTableName : "");
}


void
TableDesignerView::AskToClose(std::function<void()> close)
{
	ReadControls();
	if (fIsBusy && fIsLoaded && !Question::Confirm("Close Table Designer", "The server is still working on \"" + Title()
			+ "\". It goes on when the tab is closed, but you will not see the result. Close the tab?", "Close")) {
		return;
	}
	if (HasChanges() && !Question::Confirm("Close Table Designer", "\"" + Title() + "\" has changes that were not applied to the "
			"server. Close the tab and lose them?", "Close")) {
		return;
	}
	close();
}


void
TableDesignerView::MessageReceived(BMessage* message)
{
	const char* value = "";
	message->FindString("value", &value);
	switch (message->what) {
		case TaskQueue::kMessageRunTasks:
			fTasks->RunAll();
			break;

		// The options
		case kMessageOption:
			if (fIsLoaded && !fIsBusy) {
				fDesign.table.name = Ascii::Trim(fNameBox->Text());
				fDesign.table.comment = fCommentBox->Text();
			}
			break;
		case kMessageEngine:
			fDesign.table.engine = value;
			break;
		case kMessageCharset:
			// It comes with its own default collation
			ReadControls();
			fDesign.table.charset = value;
			for (const CollationInfo& collation : fServer.collations) {
				if (collation.isDefault && collation.charset == value)
					fDesign.table.collation = collation.name;
			}
			ShowOptions();
			break;
		case kMessageCollation:
			fDesign.table.collation = value;
			break;

		// The pages
		case kMessageAddColumn:
			AddColumn();
			break;
		case kMessageDeleteColumn:
			DeleteColumn();
			break;
		case kMessageColumnUp:
			MoveColumn(-1);
			break;
		case kMessageColumnDown:
			MoveColumn(1);
			break;
		case kMessageAddIndex:
			AddIndex();
			break;
		case kMessageDeleteIndex:
			DeleteIndex();
			break;
		case kMessageAddForeignKey:
			AddForeignKey();
			break;
		case kMessageDeleteForeignKey:
			DeleteForeignKey();
			break;

		case kMessageTriggerSelected: {
			// The list also tells about changes that were not made by the user
			const TriggerItem* item = static_cast<TriggerItem*>(fTriggerList->ItemAt(fTriggerList->CurrentSelection()));
			if (fIsShowingTriggers || item == nullptr || item->trigger == fShownTrigger)
				break;
			ReadTrigger();
			fShownTrigger = item->trigger;
			ShowTrigger();
			break;
		}
		case kMessageAddTrigger: {
			// Into the selected group, or the one of the selected trigger
			const TriggerItem* item = static_cast<TriggerItem*>(fTriggerList->ItemAt(fTriggerList->CurrentSelection()));
			const std::string group = item != nullptr ? item->group : "BEFORE INSERT";
			const size_t blank = group.find(' ');
			AddTrigger(group.substr(0, blank), group.substr(blank + 1));
			break;
		}
		case kMessageDeleteTrigger:
			DeleteTrigger();
			break;

		case kMessagePreview:
			Preview();
			break;
		case kMessageRevert:
			Revert();
			break;
		case kMessageApply:
			Apply();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}

} // namespace spyhop
