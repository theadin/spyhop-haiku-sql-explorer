#pragma once

#include "app/admin/AdminPage.h"
#include "core/admin/ServerAdmin.h"

namespace spyhop {

class RecordList;

// Who is connected to the server and what they run, with buttons to stop them
class ProcessesPage : public AdminPage {
public:
	explicit ProcessesPage(const std::shared_ptr<ServerConnection>& connection);

	void SetHideSleeping(bool isHidden);

	// Stops the statement of the selected connection, or closes the connection
	void KillSelected(bool closeConnection);

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

	// ---- For the tests ----

	RecordList* List() const { return fList; }
	std::string Summary() const;

protected:
	void Load() override;
	std::string LoadingText() const override { return "Loading connections…"; }

private:
	const ServerProcess* Selected() const;
	void ShowProcesses();
	void SelectionChanged();

	std::vector<ServerProcess> fProcesses;
	BStringView* fSummary;
	BCheckBox* fHideSleeping;
	BButton* fKillStatement;
	BButton* fKillConnection;
	RecordList* fList;
};

} // namespace spyhop
