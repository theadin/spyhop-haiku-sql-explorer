#pragma once

#include "app/dump/JobPage.h"
#include "core/dump/ScriptImporter.h"

class BTextView;

namespace spyhop {

// Runs an SQL script from a file on the server
class ImportPage : public JobPage {
public:
	explicit ImportPage(const std::shared_ptr<ServerConnection>& connection);

	// Schemas or tables may have changed
	std::function<void()> onImported;

	// The schema for statements that name none; empty for none
	void ChooseSchema(const std::string& schema);
	void SetStopOnError(bool stopOnError);

	void Start() override;

	// The errors of the last run, one in each line
	std::string Errors() const;

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

protected:
	void Load() override;
	std::string LoadingText() const override { return "Loading schemas…"; }
	void RunningChanged() override;

private:
	void ShowSchemas();

	std::vector<std::string> fSchemas;
	std::string fSchema;

	BPopUpMenu* fSchemaMenu;
	BMenuField* fSchemaField;
	BCheckBox* fStopOnError;
	BTextView* fErrors;
};

} // namespace spyhop
