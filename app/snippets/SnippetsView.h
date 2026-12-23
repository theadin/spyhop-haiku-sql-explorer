#pragma once

#include <GroupView.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/store/SnippetLibrary.h"

class BButton;
class BColumnListView;
class BMenu;
class BMenuField;
class BTextControl;

namespace spyhop {

// The Snippets tab beside the schemas: a list of saved SQL with a search box and a filter by tag. All connections show the
// same snippets.
class SnippetsView : public BGroupView {
public:
	SnippetsView();
	~SnippetsView() override;

	// ---- What the owner reacts to. Nothing is run. ----

	// Put the text at the caret of the SQL tab
	std::function<void(const std::string& sql)> onInsert;
	std::function<void(const std::string& sql)> onOpenInNewTab;

	// ---- Snippets ----

	// Those in the list, from top to bottom
	const std::vector<Snippet>& Shown() const { return fShown; }
	std::optional<Snippet> Selected() const;
	void Select(const std::string& id);

	// An empty text or tag shows everything
	void SetFilter(const std::string& text, const std::string& tag);

	void Add();
	void EditSelected();
	void DeleteSelected();
	void InsertSelected();

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	void LibraryChanged();
	void ShowList();
	void ShowTags();
	void Save(Snippet& snippet);
	void UpdateButtons();
	void ShowMenu(BPoint screenWhere);

	std::vector<Snippet> fShown;
	std::string fTag;

	BTextControl* fSearchBox;
	BMenu* fTagMenu;
	BMenuField* fTagField;
	BColumnListView* fList;
	BButton* fInsertButton;
	BButton* fNewTabButton;
	BButton* fAddButton;
	BButton* fEditButton;
	BButton* fDeleteButton;
};

} // namespace spyhop
