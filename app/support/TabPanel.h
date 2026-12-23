#pragma once

#include <GroupView.h>

#include <functional>
#include <string>
#include <vector>

class BCardView;

namespace spyhop {

class TabStrip;

// Tabs with a close button, above the content of the selected one. Haiku's own BTabView has no close buttons and gives all
// tabs the same width. The content of a tab keeps its state while another tab is shown.
class TabPanel : public BGroupView {
public:
	explicit TabPanel(const char* name);

	// ---- What the owner reacts to; all are optional ----

	// Another tab is shown; -1 when there is none any more
	std::function<void(int index)> onSelected;

	// The close button or the middle mouse button was pressed. The owner decides whether to call RemoveTab.
	std::function<void(int index)> onCloseRequested;

	// The right mouse button was pressed on a tab, or beside the tabs (-1)
	std::function<void(int index, BPoint screenWhere)> onContextMenu;

	// A double click on a tab, or beside the tabs (-1)
	std::function<void(int index)> onDoubleClick;

	// ---- Tabs ----

	// The panel becomes the owner of the content
	void AddTab(BView* content, const std::string& label, bool isClosable = true);
	void InsertTab(int index, BView* content, const std::string& label, bool isClosable = true);

	// Deletes the tab and its content. The next tab is selected, or the one before it when it was the last.
	void RemoveTab(int index);

	int CountTabs() const;
	int Selection() const;
	void Select(int index);

	BView* ContentAt(int index) const;
	BView* SelectedContent() const { return ContentAt(Selection()); }

	// -1 when the view is not the content of a tab
	int IndexOf(const BView* content) const;

	const std::string& LabelAt(int index) const;
	void SetLabel(int index, const std::string& label);

	// Shown when the mouse rests on the tab
	void SetTabToolTip(int index, const std::string& text);

private:
	friend class TabStrip;

	struct Tab {
		BView* content;
		std::string label;
		std::string toolTip;
		bool isClosable;
	};

	void ShowSelected();

	std::vector<Tab> fTabs;
	int fSelection = -1;
	TabStrip* fStrip;
	BCardView* fCards;
};

} // namespace spyhop
