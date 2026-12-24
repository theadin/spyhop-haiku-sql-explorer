#include "app/dump/ImportPage.h"

#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextView.h>

#include <algorithm>
#include <filesystem>

#include "app/support/Question.h"
#include "core/text/NumberText.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageSchema = 'isch';

} // namespace


ImportPage::ImportPage(const std::shared_ptr<ServerConnection>& connection)
	:
	JobPage(TitleOf(AdminPageKind::Import), connection, B_OPEN_PANEL, "Start import…"),
	fSchema(connection->defaultSchema.value_or("")),
	fSchemaMenu(new BPopUpMenu("")),
	fSchemaField(new BMenuField("schema", "Schema:", fSchemaMenu)),
	fStopOnError(new BCheckBox("stop on error", "Stop at the first error", nullptr)),
	fErrors(new BTextView("errors"))
{
	Bar()->AddChild(new BStringView("hint", "Runs every statement of an SQL script. A file of any size can be used."));
	fSchemaField->SetToolTip("For statements that name no schema. A script with USE chooses its own.");
	fStopOnError->SetValue(B_CONTROL_ON);
	fErrors->MakeEditable(false);
	fErrors->SetInsets(4, 4, 4, 4);
	BLayoutBuilder::Group<>(Content()->GroupLayout())
		.Add(FileRow())
		.AddGroup(B_HORIZONTAL)
			.Add(fSchemaField)
			.Add(fStopOnError)
			.AddGlue()
		.End()
		.Add(JobRow())
		.Add(new BStringView("errors label", "Errors:"))
		.Add(new BScrollView("errors scroller", fErrors, 0, false, true), 10);
	ShowStatus("Choose a file and start.");
}


void
ImportPage::AttachedToWindow()
{
	JobPage::AttachedToWindow();
	fSchemaMenu->SetTargetForItems(this);
}


void
ImportPage::MessageReceived(BMessage* message)
{
	const char* schema = "";
	if (message->what == kMessageSchema && message->FindString("schema", &schema) == B_OK)
		fSchema = schema;
	else
		JobPage::MessageReceived(message);
}


void
ImportPage::Load()
{
	Ask<std::vector<SchemaInfo>>([](QuerySource& source) { return MetadataService(source).GetSchemas(); },
		[this](std::vector<SchemaInfo> schemas) {
			fSchemas.clear();
			for (const SchemaInfo& schema : schemas) {
				if (!schema.IsSystem())
					fSchemas.push_back(schema.name);
			}
			ShowSchemas();
		});
}


void
ImportPage::ShowSchemas()
{
	// The first item is for no schema
	if (std::find(fSchemas.begin(), fSchemas.end(), fSchema) == fSchemas.end())
		fSchema.clear();
	fSchemaMenu->RemoveItems(0, fSchemaMenu->CountItems(), true);
	const auto add = [this](const std::string& schema) {
		BMessage* message = new BMessage(kMessageSchema);
		message->AddString("schema", schema.c_str());
		BMenuItem* item = new BMenuItem(schema.empty() ? "(none)" : schema.c_str(), message);
		fSchemaMenu->AddItem(item);
		item->SetMarked(schema == fSchema);
	};
	add("");
	for (const std::string& schema : fSchemas)
		add(schema);
	fSchemaMenu->SetTargetForItems(this);
}


void
ImportPage::ChooseSchema(const std::string& schema)
{
	fSchema = schema;
	ShowSchemas();
}


void
ImportPage::SetStopOnError(bool stopOnError)
{
	fStopOnError->SetValue(stopOnError ? B_CONTROL_ON : B_CONTROL_OFF);
}


std::string
ImportPage::Errors() const
{
	return fErrors->Text();
}


void
ImportPage::RunningChanged()
{
	fSchemaField->SetEnabled(!IsRunning());
	fStopOnError->SetEnabled(!IsRunning());
}


void
ImportPage::Start()
{
	std::error_code ignored;
	if (Path().empty()) {
		ChooseFile();
		return;
	}
	if (!std::filesystem::is_regular_file(Path(), ignored)) {
		Question::Inform(Title(), "There is no file \"" + Path() + "\".");
		return;
	}

	// The script itself is not shown: it can be larger than the memory
	if (!Question::Confirm(Title(), "This runs EVERY statement in\n" + Path() + "\non \"" + Connection()->Profile().name
			+ "\". Statements that drop or overwrite something will do so. Go on?", "Import")) {
		return;
	}
	fErrors->SetText("");
	const auto result = std::make_shared<ImportResult>();
	StartJob("Import of " + Path(), fSchema.empty() ? std::nullopt : std::optional(fSchema),
		[path = Path(), stopOnError = fStopOnError->Value() == B_CONTROL_ON, result, report = ProgressReporter()](DbSession& session) {
			*result = ScriptImporter::RunFile(path, session, session, stopOnError, [&](const ImportProgress& progress) {
				report(static_cast<float>(progress.fraction), NumberText::WithThousands(progress.statementCount)
					+ " statement(s) run, " + NumberText::WithThousands(progress.errorCount) + " error(s)");
			});
			if (result->end == ImportResult::End::StoppedByError)
				throw std::runtime_error("Stopped at an error.");
		},
		[this, result](const std::optional<std::string>& error) {
			// Stopped before the first statement
			const bool isStoppedEarly = error && WasStopped() && result->errorCount == 0;
			if (isStoppedEarly)
				result->end = ImportResult::End::StoppedByUser;
			const std::string counts = NumberText::WithThousands(result->statementCount) + " statement(s) run, "
				+ NumberText::WithThousands(result->errorCount) + " error(s).";
			std::string text;
			for (const std::string& line : result->errors)
				text += line + "\n";
			if (result->errorCount > result->errors.size()) {
				text += "… and " + NumberText::WithThousands(result->errorCount - result->errors.size()) + " more\n";
			}

			// What was run stays, also after an error
			std::optional<float> fraction;
			std::string status;
			if (result->errorCount == 0 && error && !isStoppedEarly) {
				status = "Failed: " + *error;
				text += *error + "\n";
			} else if (result->end == ImportResult::End::Finished) {
				status = "Done: " + counts;
				fraction = 1;
			} else if (result->end == ImportResult::End::StoppedByUser)
				status = "Stopped by you: " + counts + " What was run stays applied.";
			else
				status = "Stopped at an error: " + counts + " What was run before it stays applied.";
			if (result->uncommittedCount > 0) {
				const std::string lost = NumberText::WithThousands(result->uncommittedCount)
					+ " statement(s) were not committed by the script, so the server undid them.";
				status += " " + lost;
				text += lost + "\n";
			}
			ShowStatus(status, fraction);
			fErrors->SetText(text.c_str());
			if (!error && result->uncommittedCount > 0)
				Question::Warn(Title(), status);
			if (onImported)
				onImported();
			Reload();
		});
}

} // namespace spyhop
