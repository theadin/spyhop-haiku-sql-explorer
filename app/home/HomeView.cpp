#include "app/home/HomeView.h"

#include <Button.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <SeparatorView.h>
#include <StringView.h>

#include "app/AppServices.h"
#include "app/about/SplashView.h"
#include "app/connection/ConnectionWindow.h"
#include "app/support/ContextMenuFilter.h"
#include "app/support/Question.h"
#include "app/support/ViewTools.h"
#include "app/support/Worker.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageNew = 'cnew';
constexpr uint32 kMessageEdit = 'cedt';
constexpr uint32 kMessageDuplicate = 'cdup';
constexpr uint32 kMessageDelete = 'cdel';
constexpr uint32 kMessageOpen = 'copn';
constexpr uint32 kMessageMoveUp = 'cmup';
constexpr uint32 kMessageMoveDown = 'cmdn';
constexpr uint32 kMessageSelectionChanged = 'csel';

// The side of the orca beside the status, for the standard font size
constexpr int32 kSplashSize = 32;

// The columns of the list
enum {
	kNameColumn,
	kServerColumn,
	kSchemaColumn
};


// Saves or forgets the password as the profile says. Haiku may ask the user for permission, so this runs in the
// background.
void
UpdateSavedPassword(const ConnectionProfile& profile, const std::optional<std::string>& newPassword)
{
	if (profile.storePassword && !newPassword)
		return;
	RunInBackground([profile, newPassword] {
		if (!profile.storePassword)
			AppServices::Get().passwords.Delete(profile.id);
		else if (!AppServices::Get().passwords.Save(profile.id, profile.Summary(), *newPassword))
			Question::Warn("Password", "The password of \"" + profile.name + "\" could not be saved in the Haiku key store. "
				"Spyhop will ask for it when you connect.");
	});
}

} // namespace


HomeView::HomeView()
	:
	BGroupView("home", B_VERTICAL)
{
	// The list. Its order is the user's own, so it is not sorted by a click on a title.
	fList = new BColumnListView("connections", B_NAVIGABLE, B_FANCY_BORDER);
	fList->AddColumn(new BStringColumn("Name", 260, 80, 800, B_TRUNCATE_END), kNameColumn);
	fList->AddColumn(new BStringColumn("Server", 320, 80, 800, B_TRUNCATE_END), kServerColumn);
	fList->AddColumn(new BStringColumn("Default schema", 200, 60, 800, B_TRUNCATE_END), kSchemaColumn);
	fList->SetSortingEnabled(false);
	fList->SetSelectionMode(B_SINGLE_SELECTION_LIST);

	fStatus = new BStringView("status", "");
	fStatus->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fStatus->SetTruncation(B_TRUNCATE_END);

	// Its place stays free while it is hidden, so the list does not change its height
	fSplash = new SplashView(kSplashSize);
	fSplash->SetRunning(false);
	SetShown(fSplash, false);
	const float splashHeight = fSplash->PreferredSize().height;

	// The buttons
	BButton* newButton = new BButton("new", "New…", new BMessage(kMessageNew));
	fEditButton = new BButton("edit", "Edit…", new BMessage(kMessageEdit));
	fDuplicateButton = new BButton("duplicate", "Duplicate", new BMessage(kMessageDuplicate));
	fDeleteButton = new BButton("delete", "Delete…", new BMessage(kMessageDelete));
	fOpenButton = new BButton("open", "Open", new BMessage(kMessageOpen));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(fList)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.Add(fSplash)
			.Add(fStatus)
			.Add(BSpaceLayoutItem::CreateVerticalStrut(splashHeight))
		.End()
		.AddGroup(B_HORIZONTAL)
			.Add(newButton)
			.Add(fEditButton)
			.Add(fDuplicateButton)
			.Add(fDeleteButton)
			.AddGlue()
			.Add(fOpenButton)
		.End();
}


void
HomeView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();

	// Everything this view sends comes back to it
	fList->SetTarget(this);
	fList->SetInvocationMessage(new BMessage(kMessageOpen));
	fList->SetSelectionMessage(new BMessage(kMessageSelectionChanged));
	for (const char* name : { "new", "edit", "duplicate", "delete", "open" })
		dynamic_cast<BButton*>(FindView(name))->SetTarget(this);
	fList->ScrollView()->AddFilter(new ContextMenuFilter([this](BPoint where, BPoint screenWhere) {
		ShowContextMenu(where, screenWhere);
	}));

	Load();
}


void
HomeView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageNew:
			NewConnection();
			break;
		case kMessageEdit:
			EditSelected();
			break;
		case kMessageDuplicate:
			DuplicateSelected();
			break;
		case kMessageDelete:
			DeleteSelected();
			break;
		case kMessageOpen:
			OpenSelected();
			break;
		case kMessageMoveUp:
			MoveSelected(-1);
			break;
		case kMessageMoveDown:
			MoveSelected(1);
			break;
		case kMessageSelectionChanged:
			UpdateButtons();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
HomeView::SetPasswordStored(const std::string& connectionId)
{
	for (ConnectionProfile& profile : fProfiles) {
		if (profile.id == connectionId)
			profile.storePassword = true;
	}
	SaveAndShow(SelectedIndex());
}


void
HomeView::SetStatus(const std::string& text, bool isError)
{
	fStatus->SetHighUIColor(isError ? B_FAILURE_COLOR : B_PANEL_TEXT_COLOR);
	fStatus->SetText(text.c_str());
	fStatus->SetToolTip(text.c_str());
	SetShown(fSplash, false);
	fSplash->SetRunning(false);
}


void
HomeView::ShowProgress(const std::string& text)
{
	SetStatus(text);
	SetShown(fSplash, true);
	fSplash->SetRunning(true);
}


void
HomeView::NewConnection()
{
	ConnectionProfile profile;
	std::optional<std::string> password;
	if (!ConnectionWindow::Edit(Window(), profile, password))
		return;
	fProfiles.push_back(profile);
	SaveAndShow(static_cast<int>(fProfiles.size()) - 1);
	UpdateSavedPassword(profile, password);
}


void
HomeView::EditSelected()
{
	const int index = SelectedIndex();
	if (index < 0)
		return;
	ConnectionProfile profile = fProfiles[index];
	std::optional<std::string> password;
	if (!ConnectionWindow::Edit(Window(), profile, password))
		return;
	fProfiles[index] = profile;
	SaveAndShow(index);
	UpdateSavedPassword(profile, password);
}


void
HomeView::DuplicateSelected()
{
	const int index = SelectedIndex();
	if (index < 0)
		return;

	// The copy comes right behind the original. Its password is asked for, because a key belongs to one connection.
	ConnectionProfile copy = fProfiles[index].Duplicate();
	copy.storePassword = false;
	fProfiles.insert(fProfiles.begin() + index + 1, copy);
	SaveAndShow(index + 1);
}


void
HomeView::DeleteSelected()
{
	const int index = SelectedIndex();
	if (index < 0)
		return;
	const ConnectionProfile profile = fProfiles[index];
	if (!Question::Confirm("Delete Connection", "Delete the connection \"" + profile.name + "\"? Its remembered SQL tabs, "
			"query history and saved password are deleted too.", "Delete")) {
		return;
	}
	fProfiles.erase(fProfiles.begin() + index);
	SaveAndShow(std::min(index, static_cast<int>(fProfiles.size()) - 1));

	// What was kept for the connection goes with it
	RunInBackground([profile] {
		AppServices& services = AppServices::Get();
		services.sessions.Delete(profile.id);
		services.results.Delete(profile.id);
		services.schemaCache.Delete(profile.id);
		services.history.Clear(profile.id);
		if (profile.storePassword)
			services.passwords.Delete(profile.id);
	});
}


void
HomeView::OpenSelected()
{
	const int index = SelectedIndex();
	if (index >= 0 && onOpen)
		onOpen(ConnectionProfile(fProfiles[index]));
}


void
HomeView::MoveSelected(int offset)
{
	const int index = SelectedIndex();
	const int target = index + offset;
	if (index < 0 || target < 0 || target >= static_cast<int>(fProfiles.size()))
		return;
	std::swap(fProfiles[index], fProfiles[target]);
	SaveAndShow(target);
}


void
HomeView::Select(int index)
{
	if (index >= 0 && index < fList->CountRows())
		fList->SetFocusRow(index, true);
	UpdateButtons();
}


void
HomeView::Load()
{
	std::optional<std::vector<ConnectionProfile>> profiles = AppServices::Get().connections.Load();
	if (!profiles) {
		SetStatus("The saved connections could not be read. The file is kept as connections.json.damaged when you save.", true);
		profiles.emplace();
	}
	fProfiles = std::move(*profiles);
	FillList(fProfiles.empty() ? -1 : 0);
}


void
HomeView::SaveAndShow(int selectedIndex)
{
	if (!AppServices::Get().connections.Save(fProfiles))
		Question::Warn("Connections", "The connections could not be saved in " + AppServices::Get().dataDirectory.string() + ".");
	FillList(selectedIndex);
}


void
HomeView::FillList(int selectedIndex)
{
	fList->Clear();
	for (const ConnectionProfile& profile : fProfiles) {
		BRow* row = new BRow();
		row->SetField(new BStringField(profile.name.c_str()), kNameColumn);
		row->SetField(new BStringField(profile.Summary().c_str()), kServerColumn);
		row->SetField(new BStringField(profile.defaultSchema.value_or("").c_str()), kSchemaColumn);
		fList->AddRow(row);
	}
	Select(selectedIndex);
	SetStatus(fProfiles.empty() ? "There are no connections yet. Press \"New…\" to add one." : "");
}


int
HomeView::SelectedIndex() const
{
	BRow* row = fList->CurrentSelection();
	return row != nullptr ? fList->IndexOf(row) : -1;
}


void
HomeView::UpdateButtons()
{
	const bool hasSelection = SelectedIndex() >= 0;
	for (BButton* button : { fEditButton, fDuplicateButton, fDeleteButton, fOpenButton })
		button->SetEnabled(hasSelection);
}


void
HomeView::ShowContextMenu(BPoint where, BPoint screenWhere)
{
	if (BRow* row = fList->RowAt(where))
		fList->SetFocusRow(row, true);
	UpdateButtons();

	// The commands are switched off when they make no sense for the selection
	const int index = SelectedIndex();
	BPopUpMenu* menu = new BPopUpMenu("connection", false, false);
	const auto add = [&](const char* label, uint32 what, bool isEnabled) {
		BMenuItem* item = new BMenuItem(label, new BMessage(what));
		item->SetEnabled(isEnabled);
		menu->AddItem(item);
	};
	add("Open", kMessageOpen, index >= 0);
	menu->AddSeparatorItem();
	add("New…", kMessageNew, true);
	add("Edit…", kMessageEdit, index >= 0);
	add("Duplicate", kMessageDuplicate, index >= 0);
	add("Delete…", kMessageDelete, index >= 0);
	menu->AddSeparatorItem();
	add("Move up", kMessageMoveUp, index > 0);
	add("Move down", kMessageMoveDown, index >= 0 && index + 1 < static_cast<int>(fProfiles.size()));
	menu->SetTargetForItems(this);
	menu->SetAsyncAutoDestruct(true);
	menu->Go(screenWhere, true, false, true);
}

} // namespace spyhop
