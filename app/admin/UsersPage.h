#pragma once

#include "app/admin/AdminPage.h"
#include "core/admin/ServerAdmin.h"

class BListView;

namespace spyhop {

class EditTable;
class SqlEditor;
class TabPanel;

// The accounts of the server and what they may do, for the whole server or for one schema
class UsersPage : public AdminPage {
public:
	explicit UsersPage(const std::shared_ptr<ServerConnection>& connection);

	// These ask first when boxes were ticked and not applied. False when the user stays.
	bool SelectAccount(int index);
	bool SelectScope(const std::string& scope);

	void AddAccount();
	void SetPassword();
	void DropAccount();

	void ApplyPrivileges();
	void Revert();

	bool HasUnappliedChanges() const override { return fBefore != fAfter; }
	void AskToClose(std::function<void()> close) override;

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

	// ---- For the tests ----

	const std::vector<Account>& Accounts() const { return fAccounts; }

	// Null when there is none
	const Account* Selected() const;
	const std::vector<std::string>& Scopes() const { return fScopes; }
	EditTable* Privileges() const { return fTable; }
	BCheckBox* GrantOption() const { return fGrantOption; }
	SqlEditor* GrantsText() const { return fGrantsText; }

protected:
	void Load() override;
	std::string LoadingText() const override { return "Loading accounts…"; }

private:
	struct ServerData {
		std::vector<Account> accounts;
		std::vector<std::string> schemas;
		PrivilegeCatalog catalog;
	};

	bool MayLeave();
	void ShowAccounts(ServerData data);
	void ShowAccount();
	void LoadGrants();
	void ShowGrants(const std::vector<std::string>& lines);
	void ShowScope();
	void UpdateButtons();

	std::vector<Account> fAccounts;
	std::vector<std::string> fSchemas;
	PrivilegeCatalog fCatalog;

	// The account to select when the list is read again
	std::optional<Account> fWanted;
	int fShownAccount = -1;
	bool fIsSelecting = false;

	std::vector<Grant> fGrants;
	bool fHasGrants = false;
	std::vector<std::string> fScopes;
	std::string fScope = GrantScope::kGlobal;

	// What the table shows, and what the account has there
	std::vector<Privilege> fPrivileges;
	PrivilegeSet fBefore;
	PrivilegeSet fAfter;

	BListView* fAccountList;
	BStringView* fAccountTitle;
	BButton* fAddButton;
	BButton* fPasswordButton;
	BButton* fDropButton;
	TabPanel* fPages;
	BPopUpMenu* fScopeMenu;
	BCheckBox* fGrantOption;
	EditTable* fTable;
	BButton* fRevertButton;
	BButton* fApplyButton;
	SqlEditor* fGrantsText;
};

} // namespace spyhop
