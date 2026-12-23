#include "app/admin/VariablesPage.h"

#include <Button.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <TextControl.h>

#include <stdexcept>

#include "app/admin/RecordList.h"
#include "app/support/Question.h"
#include "app/support/TextPrompt.h"
#include "core/model/NameFilter.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageFilter = 'vflt';
constexpr uint32 kMessageGlobal = 'vglo';
constexpr uint32 kMessageSession = 'vses';
constexpr uint32 kMessageEdit = 'vedt';

} // namespace


VariablesPage::VariablesPage(const std::shared_ptr<ServerConnection>& connection)
	:
	AdminPage(TitleOf(AdminPageKind::Variables), connection, Refresh::OnRequest),
	fFilter(new BTextControl("filter", "Filter:", "", nullptr)),
	fScopeMenu(new BPopUpMenu("")),
	fEditButton(new BButton("edit", "Change value…", new BMessage(kMessageEdit))),
	fList(new RecordList("variables", { { "Name", 340 }, { "Value", 500 } }))
{
	fFilter->SetToolTip("Finds names and values");
	fFilter->SetModificationMessage(new BMessage(kMessageFilter));
	fScopeMenu->AddItem(new BMenuItem("Global", new BMessage(kMessageGlobal)));
	fScopeMenu->AddItem(new BMenuItem("Session", new BMessage(kMessageSession)));
	fScopeMenu->ItemAt(0)->SetMarked(true);
	BMenuField* scope = new BMenuField("scope", "Show:", fScopeMenu);
	scope->SetToolTip("Session shows what a new connection of this user gets. Those values can only be changed in an SQL tab.");
	Bar()->GroupLayout()->AddView(fFilter, 3);
	Bar()->GroupLayout()->AddView(scope, 1);
	BLayoutBuilder::Group<>(Content()->GroupLayout())
		.Add(fList, 10)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fEditButton)
		.End();
	fList->onSelected = [this] { SelectionChanged(); };
	fList->onInvoked = [this] { EditSelected(); };
	SelectionChanged();
}


void
VariablesPage::AttachedToWindow()
{
	AdminPage::AttachedToWindow();
	fFilter->SetTarget(this);
	fScopeMenu->SetTargetForItems(this);
	fEditButton->SetTarget(this);
}


void
VariablesPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageFilter:
			ShowVariables();
			break;
		case kMessageGlobal:
		case kMessageSession:
			ShowGlobal(message->what == kMessageGlobal);
			break;
		case kMessageEdit:
			EditSelected();
			break;
		default:
			AdminPage::MessageReceived(message);
			break;
	}
}


void
VariablesPage::SetFilter(const std::string& text)
{
	fFilter->SetText(text.c_str());
	ShowVariables();
}


void
VariablesPage::ShowGlobal(bool isGlobal)
{
	fIsGlobal = isGlobal;
	fScopeMenu->ItemAt(isGlobal ? 0 : 1)->SetMarked(true);
	SelectionChanged();
	Reload();
}


void
VariablesPage::Load()
{
	Ask<ServerValues>([isGlobal = fIsGlobal](QuerySource& source) { return ServerAdmin::ReadVariables(source, isGlobal); },
		[this](ServerValues values) {
			fVariables = std::move(values);
			ShowVariables();
		});
}


void
VariablesPage::ShowVariables()
{
	const NameFilter filter(fFilter->Text());
	std::vector<RecordList::Record> records;
	for (const auto& [name, value] : fVariables) {
		if (filter.Matches(name) || filter.Matches(value))
			records.push_back({ name, { name, value } });
	}
	fList->SetRecords(records);
	SelectionChanged();
}


void
VariablesPage::SelectionChanged()
{
	fEditButton->SetEnabled(fIsGlobal && fList->SelectedKey().has_value());
}


void
VariablesPage::EditSelected()
{
	const std::optional<std::string> name = fList->SelectedKey();
	if (!fIsGlobal || !name)
		return;
	const std::optional<std::string> value
		= TextPrompt::Ask(Window(), "Change Variable", *name + ":", fVariables[*name], "Continue");
	if (!value)
		return;
	try {
		ReviewAndRun("Change Variable", "This changes a global variable of the running server for everybody. Connections that are "
			"open may keep the old value, and the change is lost when the server restarts.",
			{ AdminSql::SetGlobalVariable(*name, *value) }, "Apply", [this](bool) { Reload(); });
	} catch (const std::invalid_argument& error) {
		Question::Warn("Change Variable", error.what());
	}
}

} // namespace spyhop
