#pragma once

#include "app/admin/AdminPage.h"
#include "core/admin/ServerAdmin.h"

class BTextControl;

namespace spyhop {

class RecordList;

// The settings of the running server. Global ones can be changed until its next start.
class VariablesPage : public AdminPage {
public:
	explicit VariablesPage(const std::shared_ptr<ServerConnection>& connection);

	void SetFilter(const std::string& text);

	// Shows the global variables, or those of the app's own session
	void ShowGlobal(bool isGlobal);

	// Asks for a new value for the selected variable
	void EditSelected();

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

	RecordList* List() const { return fList; }

protected:
	void Load() override;
	std::string LoadingText() const override { return "Loading variables…"; }

private:
	void ShowVariables();
	void SelectionChanged();

	ServerValues fVariables;
	bool fIsGlobal = true;
	BTextControl* fFilter;
	BPopUpMenu* fScopeMenu;
	BButton* fEditButton;
	RecordList* fList;
};

} // namespace spyhop
