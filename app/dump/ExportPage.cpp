#include "app/dump/ExportPage.h"

#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <Node.h>
#include <NodeInfo.h>
#include <SplitView.h>
#include <StringView.h>
#include <TextControl.h>

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>

#include "app/grid/EditTable.h"
#include "app/support/Question.h"
#include "core/text/NumberText.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageChooseAll = 'eall';
constexpr uint32 kMessageChooseNone = 'enon';
constexpr uint32 kMessageOption = 'eopt';


std::string
TimeText(const char* format, bool isUtc)
{
	const std::time_t now = std::time(nullptr);
	std::tm parts{};
	isUtc ? gmtime_r(&now, &parts) : localtime_r(&now, &parts);
	char text[64];
	return std::string(text, std::strftime(text, sizeof(text), format, &parts));
}


BCheckBox*
MakeOption(const char* name, const char* label, bool isOn, const char* toolTip)
{
	BCheckBox* box = new BCheckBox(name, label, new BMessage(kMessageOption));
	box->SetValue(isOn ? B_CONTROL_ON : B_CONTROL_OFF);
	box->SetToolTip(toolTip);
	return box;
}

} // namespace


ExportPage::ExportPage(const std::shared_ptr<ServerConnection>& connection)
	:
	JobPage(TitleOf(AdminPageKind::Export), connection, B_SAVE_PANEL, "Start export"),
	fSchemaTable(new EditTable("schemas", { { "", 34, EditTable::Column::Kind::Check },
		{ "Schema", 190, EditTable::Column::Kind::Label }, { "Chosen", 90, EditTable::Column::Kind::Label } })),
	fObjectTable(new EditTable("objects", { { "", 34, EditTable::Column::Kind::Check },
		{ "Table or view", 320, EditTable::Column::Kind::Label }, { "Kind", 90, EditTable::Column::Kind::Label } })),
	fStructure(MakeOption("structure", "Structure", true, "The CREATE statements")),
	fData(MakeOption("data", "Data", true, "The rows, as INSERT statements")),
	fDrop(MakeOption("drop", "DROP before each CREATE", true, "The script then replaces tables and views of the same name")),
	fRoutines(MakeOption("routines", "Routines, triggers and events", false,
		"All procedures, functions and events of the schemas, and the triggers of the chosen tables")),
	fSnapshot(MakeOption("snapshot", "One consistent snapshot", true,
		"All InnoDB tables as they were when the export started, although others go on working")),
	fRowsPerInsert(new BTextControl("rows per insert", "Rows per INSERT:", "500", nullptr))
{
	Bar()->AddChild(new BStringView("hint", "Writes an SQL script that this app and the mysql program can run."));

	// The schemas at the left, and the tables of the selected one at the right
	fSchemaTable->textOf = [this](int row, int column) {
		const std::string& schema = fSchemas[row];
		return column == 1 ? schema
			: std::to_string(CountChosen(schema)) + " of " + std::to_string(fObjects.at(schema).size());
	};
	fSchemaTable->isChecked = [this](int row, int) { return CountChosen(fSchemas[row]) > 0; };
	fSchemaTable->onCheck = [this](int row, int, bool isChecked) { ChooseSchema(fSchemas[row], isChecked); };
	fSchemaTable->onSelected = [this] { SchemaSelected(); };
	fObjectTable->textOf = [this](int row, int column) {
		const DumpObject& object = fObjects.at(SelectedSchema())[row];
		return column == 1 ? object.name : std::string(object.kind == DumpObject::Kind::View ? "view"
			: object.kind == DumpObject::Kind::Sequence ? "sequence" : "table");
	};
	fObjectTable->isChecked = [this](int row, int) {
		const DumpObject& object = fObjects.at(SelectedSchema())[row];
		return fChosen.contains({ object.schema, object.name });
	};
	fObjectTable->onCheck = [this](int row, int, bool isChecked) {
		const DumpObject object = fObjects.at(SelectedSchema())[row];
		ChooseObject(object.schema, object.name, isChecked);
	};

	BSplitView* split = new BSplitView(B_HORIZONTAL, 5);
	split->AddChild(fSchemaTable, 2);
	split->AddChild(fObjectTable, 3);
	fRowsPerInsert->SetExplicitMaxSize(BSize(190, B_SIZE_UNSET));
	BLayoutBuilder::Group<>(Content()->GroupLayout())
		.Add(split, 10)
		.AddGroup(B_HORIZONTAL)
			.Add(new BButton("all", "Choose all", new BMessage(kMessageChooseAll)))
			.Add(new BButton("none", "Choose none", new BMessage(kMessageChooseNone)))
			.AddGlue()
			.Add(fRowsPerInsert)
		.End()
		.AddGroup(B_HORIZONTAL)
			.Add(fStructure)
			.Add(fData)
			.Add(fDrop)
			.Add(fRoutines)
			.Add(fSnapshot)
			.AddGlue()
		.End()
		.Add(FileRow())
		.Add(JobRow());
	ShowStatus("Tick what to export, choose a file and start.");
}


void
ExportPage::AttachedToWindow()
{
	JobPage::AttachedToWindow();
	for (const char* name : { "all", "none" })
		dynamic_cast<BButton*>(FindView(name))->SetTarget(this);
	fStructure->SetTarget(this);
}


void
ExportPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageChooseAll:
		case kMessageChooseNone:
			for (const std::string& schema : fSchemas)
				ChooseSchema(schema, message->what == kMessageChooseAll);
			break;
		case kMessageOption:
			fDrop->SetEnabled(fStructure->Value() == B_CONTROL_ON);
			break;
		default:
			JobPage::MessageReceived(message);
			break;
	}
}


void
ExportPage::Load()
{
	Ask<std::vector<DumpObject>>([](QuerySource& source) { return DumpExporter::ReadObjects(source); },
		[this](std::vector<DumpObject> objects) {
			const std::string selected = SelectedSchema();
			fSchemas.clear();
			fObjects.clear();
			std::set<ObjectKey> chosen;
			for (DumpObject& object : objects) {
				if (fSchemas.empty() || fSchemas.back() != object.schema)
					fSchemas.push_back(object.schema);

				// What is still there stays chosen
				const ObjectKey key{ object.schema, object.name };
				if (fChosen.contains(key))
					chosen.insert(key);
				fObjects[object.schema].push_back(std::move(object));
			}
			fChosen = std::move(chosen);
			fSchemaTable->SetRowCount(static_cast<int>(fSchemas.size()));
			const auto place = std::find(fSchemas.begin(), fSchemas.end(), selected);
			if (!fSchemas.empty())
				fSchemaTable->Select(place == fSchemas.end() ? 0 : static_cast<int>(place - fSchemas.begin()), 1);
			SchemaSelected();
		});
}


std::string
ExportPage::SelectedSchema() const
{
	const int row = fSchemaTable->Row();
	return row >= 0 && row < static_cast<int>(fSchemas.size()) ? fSchemas[row] : std::string();
}


int
ExportPage::CountChosen(const std::string& schema) const
{
	return static_cast<int>(std::count_if(fChosen.begin(), fChosen.end(),
		[&](const ObjectKey& key) { return key.first == schema; }));
}


void
ExportPage::SchemaSelected()
{
	const auto objects = fObjects.find(SelectedSchema());
	fObjectTable->SetRowCount(objects == fObjects.end() ? 0 : static_cast<int>(objects->second.size()));
	Refresh();
}


void
ExportPage::Refresh()
{
	fSchemaTable->Refresh();
	fObjectTable->Refresh();
}


void
ExportPage::ChooseSchema(const std::string& schema, bool isChosen)
{
	const auto objects = fObjects.find(schema);
	if (objects == fObjects.end())
		return;
	for (const DumpObject& object : objects->second)
		ChooseObject(schema, object.name, isChosen);
}


void
ExportPage::ChooseObject(const std::string& schema, const std::string& name, bool isChosen)
{
	if (isChosen)
		fChosen.insert({ schema, name });
	else
		fChosen.erase({ schema, name });
	Refresh();
}


std::string
ExportPage::SuggestedName() const
{
	return TimeText("dump_%Y%m%d_%H%M.sql", false);
}


void
ExportPage::RunningChanged()
{
	for (BControl* control : std::initializer_list<BControl*>{ fStructure, fData, fDrop, fRoutines, fSnapshot, fRowsPerInsert })
		control->SetEnabled(!IsRunning());
	fSchemaTable->SetEditable(!IsRunning());
	fObjectTable->SetEditable(!IsRunning());
}


void
ExportPage::Start()
{
	// What was chosen, in the order on screen
	DumpOptions options;
	for (const std::string& schema : fSchemas) {
		for (const DumpObject& object : fObjects.at(schema)) {
			if (fChosen.contains({ object.schema, object.name }))
				options.objects.push_back(object);
		}
	}
	options.withStructure = fStructure->Value() == B_CONTROL_ON;
	options.withData = fData->Value() == B_CONTROL_ON;
	options.withDrop = fDrop->Value() == B_CONTROL_ON;
	options.withRoutines = fRoutines->Value() == B_CONTROL_ON;
	options.isSnapshot = fSnapshot->Value() == B_CONTROL_ON;
	options.rowsPerInsert = std::atoi(fRowsPerInsert->Text());

	if (options.objects.empty()) {
		Question::Inform(Title(), "Tick at least one table or schema.");
		return;
	}
	if (!options.withStructure && !options.withData && !options.withRoutines) {
		Question::Inform(Title(), "Choose the structure, the data or both.");
		return;
	}
	if (options.rowsPerInsert < 1 || options.rowsPerInsert > 100000) {
		Question::Inform(Title(), "An INSERT can have 1 to 100000 rows.");
		return;
	}
	if (Path().empty()) {
		ChooseFile();
		return;
	}
	std::error_code ignored;
	if (!fMayReplace && std::filesystem::exists(Path(), ignored)
		&& !Question::Confirm(Title(), "\"" + Path() + "\" exists already. Replace it?", "Replace")) {
		return;
	}

	// The next export to the same file asks again
	fMayReplace = false;
	const auto rowCount = std::make_shared<uint64_t>(0);
	StartJob("Export to " + Path(), std::nullopt,
		[options, path = Path(), time = TimeText("%Y-%m-%d %H:%M:%S UTC", true), rowCount, report = ProgressReporter()](
				DbSession& session) {
			DumpExporter exporter(session, session);
			exporter.onProgress = [&](const DumpProgress& progress) {
				report(static_cast<float>(progress.objectsDone) / static_cast<float>(progress.objectCount),
					progress.objectName + " — " + NumberText::WithThousands(progress.rowCount) + " row(s) written");
			};
			*rowCount = exporter.WriteFile(path, options, time);

			// Tell Tracker what kind of file it is
			BNode node(path.c_str());
			BNodeInfo(&node).SetType("text/plain");
		},
		[this, count = options.objects.size(), path = Path(), rowCount](const std::optional<std::string>& error) {
			if (!error) {
				ShowStatus("Done: " + NumberText::WithThousands(count) + " object(s) with " + NumberText::WithThousands(*rowCount)
					+ " row(s) written to " + path, 1);
				return;
			}
			ShowStatus(WasStopped() ? "Stopped. No file was written." : "Failed: " + *error, 0);
			if (!WasStopped())
				Question::Warn(Title(), "The export failed, and no file was written. " + *error);
		});
}

} // namespace spyhop
