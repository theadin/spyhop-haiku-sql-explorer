#include "app/admin/UsersPage.h"

#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <SplitView.h>
#include <StringView.h>
#include <Window.h>

#include <algorithm>

#include "app/admin/AccountWindow.h"
#include "app/editor/SqlEditor.h"
#include "app/grid/EditTable.h"
#include "app/support/Question.h"
#include "app/support/TabPanel.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageAccount = 'uacc';
constexpr uint32 kMessageAdd = 'uadd';
constexpr uint32 kMessagePassword = 'upwd';
constexpr uint32 kMessageDrop = 'udrp';
constexpr uint32 kMessageScope = 'uscp';
constexpr uint32 kMessageGrantOption = 'ugop';
constexpr uint32 kMessageRevert = 'urev';
constexpr uint32 kMessageApply = 'uapp';


// What the menu calls a scope. A pattern with wildcards is shown as it is, because it can be for several schemas.
std::string
ScopeLabel(const std::string& scope)
{
	if (scope == GrantScope::kGlobal)
		return "Whole server (*.*)";
	const std::string name = GrantScope::NameOf(scope);
	return GrantScope::PatternFor(name) == scope ? "Schema " + name : "Schemas like " + scope;
}

} // namespace


UsersPage::UsersPage(const std::shared_ptr<ServerConnection>& connection)
	:
	AdminPage(TitleOf(AdminPageKind::Users), connection, Refresh::OnRequest),
	fAccountList(new BListView("accounts")),
	fAccountTitle(new BStringView("account title", "")),
	fAddButton(new BButton("add", "Add account…", new BMessage(kMessageAdd))),
	fPasswordButton(new BButton("password", "Set password…", new BMessage(kMessagePassword))),
	fDropButton(new BButton("drop", "Drop account…", new BMessage(kMessageDrop))),
	fPages(new TabPanel("account pages")),
	fScopeMenu(new BPopUpMenu("")),
	fGrantOption(new BCheckBox("grant option", "May pass these on (GRANT OPTION)", new BMessage(kMessageGrantOption))),
	fTable(new EditTable("privileges", { { "Granted", 70, EditTable::Column::Kind::Check },
		{ "Privilege", 230, EditTable::Column::Kind::Label }, { "What it allows", 460, EditTable::Column::Kind::Label } })),
	fRevertButton(new BButton("revert", "Revert", new BMessage(kMessageRevert))),
	fApplyButton(new BButton("apply", "Apply…", new BMessage(kMessageApply))),
	fGrantsText(new SqlEditor("grants", true))
{
	// The bar has the account's name and what can be done with it
	fAccountTitle->SetFont(be_bold_font);
	fAccountTitle->SetTruncation(B_TRUNCATE_END);
	fAccountTitle->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
	fAccountTitle->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	Bar()->AddChild(fAddButton);
	Bar()->GroupLayout()->AddView(fAccountTitle, 10);
	Bar()->AddChild(fPasswordButton);
	Bar()->AddChild(fDropButton);

	// The table of the chosen place
	fTable->textOf = [this](int row, int column) { return column == 1 ? fPrivileges[row].name : fPrivileges[row].description; };
	fTable->isChecked = [this](int row, int) { return fAfter.Has(fPrivileges[row].name); };
	fTable->isBold = [this](int row, int) { return fAfter.Has(fPrivileges[row].name) != fBefore.Has(fPrivileges[row].name); };
	fTable->onCheck = [this](int row, int, bool isChecked) {
		fAfter.Set(fPrivileges[row].name, isChecked);
		UpdateButtons();
	};
	BMenuField* scope = new BMenuField("scope", "Where:", fScopeMenu);
	scope->SetExplicitMinSize(BSize(200, B_SIZE_UNSET));
	BGroupView* privileges = new BGroupView(B_VERTICAL, 4);
	BLayoutBuilder::Group<>(privileges, B_VERTICAL, 4)
		.SetInsets(0, 4, 0, 0)
		.AddGroup(B_HORIZONTAL)
			.Add(scope, 3)
			.Add(fGrantOption, 1)
		.End()
		.Add(fTable, 10)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fRevertButton)
			.Add(fApplyButton)
		.End();
	fPages->AddTab(privileges, "Privileges", false);
	fPages->AddTab(fGrantsText, "Grants (SQL)", false);

	BScrollView* scroller = new BScrollView("accounts scroller", fAccountList, 0, false, true);
	scroller->SetExplicitMinSize(BSize(140, 80));
	BSplitView* split = new BSplitView(B_HORIZONTAL, 5);
	split->AddChild(scroller, 1);
	split->AddChild(fPages, 3);
	Content()->GroupLayout()->AddView(split, 10);
	UpdateButtons();
}


void
UsersPage::AttachedToWindow()
{
	AdminPage::AttachedToWindow();
	for (BButton* button : { fAddButton, fPasswordButton, fDropButton, fRevertButton, fApplyButton })
		button->SetTarget(this);
	fGrantOption->SetTarget(this);
	fScopeMenu->SetTargetForItems(this);
	fAccountList->SetTarget(this);
	fAccountList->SetSelectionMessage(new BMessage(kMessageAccount));
}


void
UsersPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageAccount:
			SelectAccount(fAccountList->CurrentSelection());
			break;
		case kMessageScope: {
			const char* scope = nullptr;
			if (message->FindString("scope", &scope) == B_OK)
				SelectScope(scope);
			break;
		}
		case kMessageGrantOption:
			fAfter.withGrantOption = fGrantOption->Value() == B_CONTROL_ON;
			UpdateButtons();
			break;
		case kMessageAdd:
			AddAccount();
			break;
		case kMessagePassword:
			SetPassword();
			break;
		case kMessageDrop:
			DropAccount();
			break;
		case kMessageRevert:
			Revert();
			break;
		case kMessageApply:
			ApplyPrivileges();
			break;
		default:
			AdminPage::MessageReceived(message);
			break;
	}
}


void
UsersPage::AskToClose(std::function<void()> close)
{
	if (MayLeave())
		close();
}


bool
UsersPage::MayLeave()
{
	return !HasUnappliedChanges() || Question::Confirm(Title(), "The privileges of " + Selected()->DisplayName()
		+ " have changes that were not applied to the server. Lose them?", "Lose changes");
}


// #pragma mark - Accounts


const Account*
UsersPage::Selected() const
{
	return fShownAccount >= 0 ? &fAccounts[fShownAccount] : nullptr;
}


void
UsersPage::Load()
{
	// Reading everything again would take the ticks away
	if (!MayLeave())
		return;
	fAfter = fBefore;
	Ask<ServerData>(
		[isMariaDb = Connection()->IsMariaDb()](QuerySource& source) {
			ServerData data;
			data.accounts = ServerAdmin::ReadAccounts(source, isMariaDb);
			data.catalog = ServerAdmin::ReadPrivileges(source);
			for (const SchemaInfo& schema : MetadataService(source).GetSchemas())
				data.schemas.push_back(schema.name);
			return data;
		},
		[this](ServerData data) { ShowAccounts(std::move(data)); });
}


void
UsersPage::ShowAccounts(ServerData data)
{
	if (!fWanted && Selected() != nullptr)
		fWanted = *Selected();
	fAccounts = std::move(data.accounts);
	fSchemas = std::move(data.schemas);
	fCatalog = std::move(data.catalog);

	// The same account stays selected, otherwise the first one is
	fShownAccount = fAccounts.empty() ? -1 : 0;
	fIsSelecting = true;
	fAccountList->DeselectAll();
	while (BListItem* item = fAccountList->RemoveItem(static_cast<int32>(0)))
		delete item;
	for (size_t i = 0; i < fAccounts.size(); i++) {
		fAccountList->AddItem(new BStringItem((fAccounts[i].DisplayName() + (fAccounts[i].isRole ? " (role)" : "")).c_str()));
		if (fWanted && fAccounts[i].IsSame(*fWanted))
			fShownAccount = static_cast<int>(i);
	}
	fWanted.reset();
	fAccountList->Select(fShownAccount);
	fAccountList->ScrollToSelection();
	fIsSelecting = false;
	ShowAccount();
}


bool
UsersPage::SelectAccount(int index)
{
	if (fIsSelecting || index == fShownAccount)
		return true;
	if (index < 0 || !MayLeave()) {
		fAccountList->Select(fShownAccount);
		return false;
	}
	fShownAccount = index;
	fAccountList->Select(index);
	ShowAccount();
	return true;
}


void
UsersPage::ShowAccount()
{
	const Account* account = Selected();
	std::string title;
	if (account != nullptr) {
		title = account->DisplayName() + (account->isRole ? " (role)" : account->plugin.empty() ? "" : " · logs in with "
			+ account->plugin);
	}
	fAccountTitle->SetText(title.c_str());

	// The table is empty until the server has answered
	fHasGrants = false;
	ShowGrants({});
	UpdateButtons();
	LoadGrants();
}


void
UsersPage::AddAccount()
{
	const std::optional<AccountWindow::Answer> answer = AccountWindow::AskForAccount(Window());
	if (!answer)
		return;
	const Account account = { answer->userName, answer->host, "", false };
	ReviewAndRun("New Account", answer->password.empty()
			? "This creates an account WITHOUT A PASSWORD: anybody who can reach the server from that host can use it. It has no "
				"privileges yet."
			: "This creates the account. The password is hidden here. It has no privileges yet.",
		{ AdminSql::CreateUser(account, answer->password) }, "Create", [this, account](bool isChanged) {
			if (isChanged) {
				fWanted = account;
				Reload();
			}
		});
}


void
UsersPage::SetPassword()
{
	if (Selected() == nullptr || Selected()->isRole)
		return;
	const Account account = *Selected();
	const std::optional<std::string> password = AccountWindow::AskForPassword(Window(), account.DisplayName());
	if (!password)
		return;
	ReviewAndRun("Set Password", "This changes the password. It is hidden here. Connections that are open stay open; new ones need the "
		"new password.", { AdminSql::SetPassword(account, *password) }, "Change password", [account](bool isChanged) {
			if (isChanged)
				Question::Inform("Set Password", "The password of " + account.DisplayName() + " was changed.");
		});
}


void
UsersPage::DropAccount()
{
	if (Selected() == nullptr)
		return;
	const Account account = *Selected();
	ReviewAndRun("Drop Account", "This deletes " + account.DisplayName() + " with all its privileges. It cannot be undone.",
		{ AdminSql::DropAccount(account) }, "Drop", [this](bool isChanged) {
			if (isChanged) {
				fAfter = fBefore;
				Reload();
			}
		});
}


// #pragma mark - Privileges


void
UsersPage::LoadGrants()
{
	if (Selected() == nullptr)
		return;
	Ask<std::vector<std::string>>(
		[account = *Selected()](QuerySource& source) { return ServerAdmin::ReadGrants(source, account); },
		[this, account = *Selected()](std::vector<std::string> lines) {
			// Another account may be selected by now
			if (Selected() == nullptr || !Selected()->IsSame(account))
				return;
			fHasGrants = true;
			ShowGrants(lines);
		});
}


void
UsersPage::ShowGrants(const std::vector<std::string>& lines)
{
	fGrants.clear();
	std::string text;
	for (const std::string& line : lines) {
		text += Grant::WithoutSecrets(line) + ";\n";
		if (std::optional<Grant> grant = Grant::Parse(line, fCatalog))
			fGrants.push_back(std::move(*grant));
	}
	fGrantsText->SetSql(text);

	// The whole server, then the places where the account has something, then all other schemas
	fScopes = { GrantScope::kGlobal };
	const auto add = [this](const std::string& scope) {
		if (std::find(fScopes.begin(), fScopes.end(), scope) == fScopes.end())
			fScopes.push_back(scope);
	};
	for (const Grant& grant : fGrants)
		add(grant.scope);
	for (const std::string& schema : fSchemas)
		add(GrantScope::PatternFor(schema));

	// The place stays the same when another account is selected
	if (std::find(fScopes.begin(), fScopes.end(), fScope) == fScopes.end())
		fScope = GrantScope::kGlobal;
	fScopeMenu->RemoveItems(0, fScopeMenu->CountItems(), true);
	for (const std::string& scope : fScopes) {
		BMessage* message = new BMessage(kMessageScope);
		message->AddString("scope", scope.c_str());
		BMenuItem* item = new BMenuItem(ScopeLabel(scope).c_str(), message);
		fScopeMenu->AddItem(item);
		item->SetMarked(scope == fScope);
	}
	fScopeMenu->SetTargetForItems(this);
	ShowScope();
}


bool
UsersPage::SelectScope(const std::string& scope)
{
	const auto markCurrent = [this] {
		const auto place = std::find(fScopes.begin(), fScopes.end(), fScope);
		if (BMenuItem* item = fScopeMenu->ItemAt(static_cast<int32>(place - fScopes.begin())))
			item->SetMarked(true);
	};
	if (scope == fScope)
		return true;
	if (!MayLeave()) {
		markCurrent();
		return false;
	}
	fScope = scope;
	markCurrent();
	ShowScope();
	return true;
}


void
UsersPage::ShowScope()
{
	fPrivileges = fHasGrants ? fCatalog.For(fScope) : std::vector<Privilege>();
	fBefore = PrivilegeSet::Of(fGrants, fScope);
	Revert();
}


void
UsersPage::Revert()
{
	fAfter = fBefore;
	fGrantOption->SetValue(fAfter.withGrantOption ? B_CONTROL_ON : B_CONTROL_OFF);
	fTable->SetRowCount(static_cast<int>(fPrivileges.size()));
	UpdateButtons();
}


void
UsersPage::ApplyPrivileges()
{
	if (Selected() == nullptr || !HasUnappliedChanges())
		return;
	const Account account = *Selected();
	ReviewAndRun("Privileges", "This changes what " + account.DisplayName() + " may do.",
		AdminSql::ChangePrivileges(account, fScope, fBefore, fAfter), "Apply", [this](bool isChanged) {
			// After an error at the start the ticks stay, so they can be put right
			if (isChanged)
				LoadGrants();
		});
}


void
UsersPage::UpdateButtons()
{
	const Account* account = Selected();
	fPasswordButton->SetEnabled(account != nullptr && !account->isRole);
	fDropButton->SetEnabled(account != nullptr);
	fGrantOption->SetEnabled(fHasGrants);
	fRevertButton->SetEnabled(HasUnappliedChanges());
	fApplyButton->SetEnabled(HasUnappliedChanges());
	fTable->Refresh();
}

} // namespace spyhop
