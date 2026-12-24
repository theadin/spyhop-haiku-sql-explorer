#pragma once

#include <map>
#include <set>

#include "app/dump/JobPage.h"
#include "core/dump/DumpExporter.h"

namespace spyhop {

class EditTable;

// Writes chosen tables and views to an SQL script
class ExportPage : public JobPage {
public:
	explicit ExportPage(const std::shared_ptr<ServerConnection>& connection);

	// All tables and views of a schema, or one of them
	void ChooseSchema(const std::string& schema, bool isChosen);
	void ChooseObject(const std::string& schema, const std::string& name, bool isChosen);

	void Start() override;

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

	// ---- For the tests ----

	EditTable* SchemaTable() const { return fSchemaTable; }
	EditTable* ObjectTable() const { return fObjectTable; }
	const std::vector<std::string>& Schemas() const { return fSchemas; }
	BCheckBox* RoutinesBox() const { return fRoutines; }

protected:
	void Load() override;
	std::string LoadingText() const override { return "Loading tables…"; }
	void RunningChanged() override;
	std::string SuggestedName() const override;

private:
	using ObjectKey = std::pair<std::string, std::string>;

	void SchemaSelected();
	void Refresh();
	std::string SelectedSchema() const;
	int CountChosen(const std::string& schema) const;

	std::vector<std::string> fSchemas;
	std::map<std::string, std::vector<DumpObject>> fObjects;
	std::set<ObjectKey> fChosen;

	EditTable* fSchemaTable;
	EditTable* fObjectTable;
	BCheckBox* fStructure;
	BCheckBox* fData;
	BCheckBox* fDrop;
	BCheckBox* fRoutines;
	BCheckBox* fSnapshot;
	BTextControl* fRowsPerInsert;
};

} // namespace spyhop
