#pragma once

#include <GroupView.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/model/ConnectionProfile.h"

class BButton;
class BColumnListView;
class BStringView;

namespace spyhop {

class SplashView;

// The first tab: the list of saved connections, which can be created, edited, moved and opened
class HomeView : public BGroupView {
public:
	HomeView();

	// The user wants to open a connection
	std::function<void(const ConnectionProfile& profile)> onOpen;

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

	const std::vector<ConnectionProfile>& Profiles() const { return fProfiles; }

	// Remembers that the password of a connection is now saved
	void SetPasswordStored(const std::string& connectionId);

	// The line below the list
	void SetStatus(const std::string& text, bool isError = false);

	// The same for something that takes time, for example "Connecting to Local…". The small orca beside it leaps until the
	// next SetStatus. The list can be used meanwhile.
	void ShowProgress(const std::string& text);

	// ---- The commands of the buttons and the menu ----

	void NewConnection();
	void EditSelected();
	void DuplicateSelected();
	void DeleteSelected();
	void OpenSelected();

	// Moves the selected connection up (-1) or down (1)
	void MoveSelected(int offset);

	void Select(int index);

private:
	void Load();

	// Writes the file and fills the list again, with this connection selected
	void SaveAndShow(int selectedIndex);
	void FillList(int selectedIndex);
	int SelectedIndex() const;
	void UpdateButtons();
	void ShowContextMenu(BPoint where, BPoint screenWhere);

	std::vector<ConnectionProfile> fProfiles;
	BColumnListView* fList;
	BStringView* fStatus;
	SplashView* fSplash;
	BButton* fEditButton;
	BButton* fDuplicateButton;
	BButton* fDeleteButton;
	BButton* fOpenButton;
};

} // namespace spyhop
