#include "app/support/TabPanel.h"

#include <CardLayout.h>
#include <CardView.h>
#include <ControlLook.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <String.h>
#include <Window.h>

#include <algorithm>
#include <cmath>

namespace spyhop {

namespace {

constexpr float kMinTabWidth = 80;
constexpr float kMaxTabWidth = 280;

// Space left and right of the label, and the size of the close button
constexpr float kLabelPadding = 12;
constexpr float kCloseSize = 9;
constexpr float kCloseSpace = 22;

// Width of the button that lists all tabs, shown when they do not fit
constexpr float kListButtonWidth = 20;

} // namespace


// The row of tabs
class TabStrip : public BView {
public:
	explicit TabStrip(TabPanel& panel)
		:
		BView("tab strip", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
		fPanel(panel)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
		SetHighUIColor(B_PANEL_TEXT_COLOR);

		// The height follows the font
		font_height height;
		be_plain_font->GetHeight(&height);
		const float stripHeight = std::ceil(height.ascent + height.descent + height.leading) + 12;
		SetExplicitMinSize(BSize(kMinTabWidth, stripHeight));
		SetExplicitPreferredSize(BSize(kMinTabWidth, stripHeight));
		SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, stripHeight));
	}

	void Draw(BRect updateRect) override
	{
		// The line below the tabs, which the selected tab interrupts
		const rgb_color base = ui_color(B_PANEL_BACKGROUND_COLOR);
		BRect frame = Bounds();
		be_control_look->DrawTabFrame(this, frame, updateRect, base, 0, BControlLook::B_BOTTOM_BORDER, B_NO_BORDER);

		// The selected tab is drawn last, because it covers the edges of its neighbours
		const int last = fPanel.CountTabs() - 1;
		for (int i = 0; i <= last; i++) {
			if (i != fPanel.Selection())
				DrawTab(i, updateRect);
		}
		if (fPanel.Selection() >= 0)
			DrawTab(fPanel.Selection(), updateRect);

		if (Overflows())
			DrawListButton(updateRect);
	}

	void MouseDown(BPoint where) override
	{
		int32 buttons = B_PRIMARY_MOUSE_BUTTON;
		int32 clicks = 1;
		if (BMessage* message = Window()->CurrentMessage()) {
			message->FindInt32("buttons", &buttons);
			message->FindInt32("clicks", &clicks);
		}

		// The list of all tabs
		if (Overflows() && where.x >= Bounds().right - kListButtonWidth) {
			ShowTabList();
			return;
		}

		const int index = TabAt(where);
		if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
			if (index >= 0)
				fPanel.Select(index);
			if (fPanel.onContextMenu)
				fPanel.onContextMenu(index, ConvertToScreen(where));
			return;
		}

		const bool isOnClose = index >= 0 && fPanel.fTabs[index].isClosable
			&& ((buttons & B_TERTIARY_MOUSE_BUTTON) != 0 || CloseFrame(index).InsetByCopy(-4, -4).Contains(where));
		if (isOnClose) {
			if (fPanel.onCloseRequested)
				fPanel.onCloseRequested(index);
			return;
		}

		if (index >= 0)
			fPanel.Select(index);
		if (clicks == 2 && fPanel.onDoubleClick)
			fPanel.onDoubleClick(index);
	}

	void MouseMoved(BPoint where, uint32 transit, const BMessage*) override
	{
		// The close button under the mouse is drawn darker
		const int index = transit == B_EXITED_VIEW ? -1 : TabAt(where);
		const int hovered = index >= 0 && fPanel.fTabs[index].isClosable
			&& CloseFrame(index).InsetByCopy(-4, -4).Contains(where) ? index : -1;
		if (hovered != fHoveredClose) {
			fHoveredClose = hovered;
			Invalidate();
		}
	}

	bool GetToolTipAt(BPoint point, BToolTip** toolTip) override
	{
		const int index = TabAt(point);
		if (index < 0 || fPanel.fTabs[index].toolTip.empty())
			return false;
		SetToolTip(fPanel.fTabs[index].toolTip.c_str());
		*toolTip = ToolTip();
		return true;
	}

	void MessageReceived(BMessage* message) override
	{
		// The wheel moves the tabs when they do not fit
		float delta = 0;
		if (message->what == B_MOUSE_WHEEL_CHANGED && Overflows()) {
			if (message->FindFloat("be:wheel_delta_y", &delta) == B_OK && delta != 0) {
				fOffset += delta * 40;
				LimitOffset();
				Invalidate();
			}
			return;
		}
		BView::MessageReceived(message);
	}

	void FrameResized(float, float) override
	{
		LimitOffset();
		Invalidate();
	}

	// The tabs, their labels or the selection changed
	void Update()
	{
		// Bring the selected tab into view
		if (fPanel.Selection() >= 0) {
			const BRect frame = TabFrame(fPanel.Selection());
			if (frame.left < 0)
				fOffset += frame.left;
			else if (frame.right > VisibleWidth())
				fOffset += std::min(frame.right - VisibleWidth(), frame.left);
		}
		LimitOffset();
		fHoveredClose = -1;
		Invalidate();
	}

private:
	// A tab always has the width of its bold label, so it does not grow or shrink when it is selected
	float TabWidth(int index) const
	{
		const TabPanel::Tab& tab = fPanel.fTabs[index];
		const float width = std::ceil(be_bold_font->StringWidth(tab.label.c_str())) + 2 * kLabelPadding
			+ (tab.isClosable ? kCloseSpace - kLabelPadding / 2 : 0);
		return std::clamp(width, kMinTabWidth, kMaxTabWidth);
	}

	BRect TabFrame(int index) const
	{
		float left = -fOffset;
		for (int i = 0; i < index; i++)
			left += TabWidth(i);
		return BRect(left, 0, left + TabWidth(index), Bounds().bottom);
	}

	BRect CloseFrame(int index) const
	{
		const BRect tab = TabFrame(index);
		const float top = std::floor((tab.Height() - kCloseSize) / 2) + 1;
		const float left = tab.right - kCloseSpace + 4;
		return BRect(left, top, left + kCloseSize - 1, top + kCloseSize - 1);
	}

	int TabAt(BPoint where) const
	{
		for (int i = 0; i < fPanel.CountTabs(); i++) {
			const BRect frame = TabFrame(i);
			if (where.x >= frame.left && where.x < frame.right)
				return i;
		}
		return -1;
	}

	float TotalWidth() const
	{
		float width = 0;
		for (int i = 0; i < fPanel.CountTabs(); i++)
			width += TabWidth(i);
		return width;
	}

	bool Overflows() const { return TotalWidth() > Bounds().Width(); }
	float VisibleWidth() const { return Bounds().Width() - (Overflows() ? kListButtonWidth : 0); }
	void LimitOffset() { fOffset = std::clamp(fOffset, 0.0f, std::max(0.0f, TotalWidth() - VisibleWidth())); }

	void DrawTab(int index, BRect updateRect)
	{
		BRect frame = TabFrame(index);
		if (!frame.Intersects(updateRect))
			return;

		// The shape of the tab
		const bool isSelected = index == fPanel.Selection();
		const rgb_color base = ui_color(B_PANEL_BACKGROUND_COLOR);
		const uint32 borders = BControlLook::B_ALL_BORDERS;
		const int last = fPanel.CountTabs() - 1;
		if (isSelected) {
			be_control_look->DrawActiveTab(this, frame, updateRect, base, 0, borders, BControlLook::B_TOP_BORDER, index,
				fPanel.Selection(), 0, last);
		} else {
			frame.top += 3;
			be_control_look->DrawInactiveTab(this, frame, updateRect, base, 0, borders, BControlLook::B_TOP_BORDER, index,
				fPanel.Selection(), 0, last);
		}

		// The label, shortened when it is too long, and bold on the selected tab
		const TabPanel::Tab& tab = fPanel.fTabs[index];
		const BRect full = TabFrame(index);
		SetFont(isSelected ? be_bold_font : be_plain_font);
		BString label(tab.label.c_str());
		TruncateString(&label, B_TRUNCATE_MIDDLE,
			full.Width() - 2 * kLabelPadding - (tab.isClosable ? kCloseSpace - kLabelPadding / 2 : 0) + 2);
		font_height height;
		GetFontHeight(&height);
		SetHighUIColor(B_PANEL_TEXT_COLOR);
		SetDrawingMode(B_OP_OVER);
		DrawString(label.String(), BPoint(full.left + kLabelPadding,
			std::floor((full.Height() + height.ascent - height.descent) / 2) + 2));

		// The close button
		if (tab.isClosable) {
			const BRect close = CloseFrame(index);
			SetHighColor(mix_color(base, ui_color(B_PANEL_TEXT_COLOR), index == fHoveredClose ? 255 : 130));
			SetPenSize(index == fHoveredClose ? 2 : 1.5);
			StrokeLine(close.LeftTop(), close.RightBottom());
			StrokeLine(close.LeftBottom(), close.RightTop());
			SetPenSize(1);
		}
		SetDrawingMode(B_OP_COPY);
	}

	void DrawListButton(BRect updateRect)
	{
		// Cover the tabs behind it, then an arrow
		BRect frame = Bounds();
		frame.left = frame.right - kListButtonWidth;
		SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
		FillRect(frame, B_SOLID_LOW);
		BRect arrow = frame.InsetByCopy(4, 8);
		be_control_look->DrawArrowShape(this, arrow, updateRect, ui_color(B_PANEL_BACKGROUND_COLOR),
			BControlLook::B_DOWN_ARROW);
	}

	void ShowTabList()
	{
		BPopUpMenu* menu = new BPopUpMenu("tabs", false, false);
		for (int i = 0; i < fPanel.CountTabs(); i++) {
			BMenuItem* item = new BMenuItem(fPanel.LabelAt(i).c_str(), nullptr);
			item->SetMarked(i == fPanel.Selection());
			menu->AddItem(item);
		}
		BMenuItem* chosen = menu->Go(ConvertToScreen(BPoint(Bounds().right - kListButtonWidth, Bounds().bottom)));
		if (chosen != nullptr)
			fPanel.Select(menu->IndexOf(chosen));
		delete menu;
	}

	TabPanel& fPanel;
	float fOffset = 0;
	int fHoveredClose = -1;
};


TabPanel::TabPanel(const char* name)
	:
	BGroupView(name, B_VERTICAL, 0),
	fStrip(new TabStrip(*this)),
	fCards(new BCardView("tab contents"))
{
	AddChild(fStrip);
	AddChild(fCards);
}


void
TabPanel::AddTab(BView* content, const std::string& label, bool isClosable)
{
	InsertTab(CountTabs(), content, label, isClosable);
}


void
TabPanel::InsertTab(int index, BView* content, const std::string& label, bool isClosable)
{
	fTabs.insert(fTabs.begin() + index, Tab{ content, label, "", isClosable });
	fCards->CardLayout()->AddView(index, content);

	// The first tab is shown at once; the others wait until they are selected
	if (fSelection >= index)
		fSelection++;
	if (fSelection < 0)
		Select(0);
	else
		ShowSelected();
}


void
TabPanel::RemoveTab(int index)
{
	BView* content = fTabs[index].content;
	fTabs.erase(fTabs.begin() + index);
	content->RemoveSelf();
	delete content;

	// Keep the selected tab, or take the one that is now at its place
	const bool wasSelected = index == fSelection;
	if (fSelection > index || fSelection >= CountTabs())
		fSelection--;
	ShowSelected();
	if (wasSelected && onSelected)
		onSelected(fSelection);
}


int
TabPanel::CountTabs() const
{
	return static_cast<int>(fTabs.size());
}


int
TabPanel::Selection() const
{
	return fSelection;
}


void
TabPanel::Select(int index)
{
	if (index == fSelection || index < 0 || index >= CountTabs())
		return;
	fSelection = index;
	ShowSelected();
	if (onSelected)
		onSelected(index);
}


BView*
TabPanel::ContentAt(int index) const
{
	return index >= 0 && index < CountTabs() ? fTabs[index].content : nullptr;
}


int
TabPanel::IndexOf(const BView* content) const
{
	for (int i = 0; i < CountTabs(); i++) {
		if (fTabs[i].content == content)
			return i;
	}
	return -1;
}


const std::string&
TabPanel::LabelAt(int index) const
{
	return fTabs[index].label;
}


void
TabPanel::SetLabel(int index, const std::string& label)
{
	if (fTabs[index].label == label)
		return;
	fTabs[index].label = label;
	fStrip->Update();
}


void
TabPanel::SetTabToolTip(int index, const std::string& text)
{
	fTabs[index].toolTip = text;
}


void
TabPanel::ShowSelected()
{
	if (fSelection >= 0)
		fCards->CardLayout()->SetVisibleItem(fSelection);
	fStrip->Update();
}

} // namespace spyhop
