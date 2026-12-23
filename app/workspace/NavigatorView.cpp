#include "app/workspace/NavigatorView.h"

#include <ControlLook.h>
#include <LayoutBuilder.h>
#include <MessageFilter.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <String.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>

#include <algorithm>
#include <cmath>

#include "app/connection/ServerConnection.h"
#include "app/support/ClipboardText.h"
#include "app/support/Colours.h"
#include "core/sql/SqlIdentifier.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageFilterChanged = 'nflt';

// Width of the arrow that opens an entry, which is also how far each level is indented
constexpr float kLevelWidth = 16;

// Marks a drag from the navigator, so the editor knows it (see SqlEditor)
constexpr const char* kDragMark = "spyhop:name";


// The Escape key clears the filter
class ClearOnEscape : public BMessageFilter {
public:
	explicit ClearOnEscape(BTextControl* control)
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE, B_KEY_DOWN),
		fControl(control)
	{
	}

	filter_result Filter(BMessage* message, BHandler**) override
	{
		const char* bytes = nullptr;
		if (message->FindString("bytes", &bytes) != B_OK || bytes[0] != B_ESCAPE || fControl->Text()[0] == '\0')
			return B_DISPATCH_MESSAGE;
		fControl->SetText("");
		return B_SKIP_MESSAGE;
	}

private:
	BTextControl* fControl;
};


std::vector<NavigatorTree::Child>
ReadChildren(MetadataService& metadata, NavigatorNode::Kind kind, const std::string& schema, const std::string& name)
{
	using Kind = NavigatorNode::Kind;
	std::vector<NavigatorTree::Child> children;
	switch (kind) {
		case Kind::TablesFolder:
		case Kind::ViewsFolder:
			for (const TableInfo& table : metadata.GetTables(schema)) {
				if (table.isView && kind == Kind::ViewsFolder)
					children.push_back({ Kind::View, table.name, "" });
				else if (!table.isView && kind == Kind::TablesFolder)
					children.push_back({ Kind::Table, table.name, table.engine.value_or("") });
			}
			break;
		case Kind::ProceduresFolder:
		case Kind::FunctionsFolder:
			for (const RoutineInfo& routine : metadata.GetRoutines(schema)) {
				if (routine.isFunction == (kind == Kind::FunctionsFolder))
					children.push_back({ routine.isFunction ? Kind::Function : Kind::Procedure, routine.name, "" });
			}
			break;
		case Kind::TriggersFolder:
			for (const TriggerInfo& trigger : metadata.GetTriggers(schema)) {
				children.push_back({ Kind::Trigger, trigger.name,
					trigger.timing + " " + trigger.event + " on " + trigger.tableName });
			}
			break;
		case Kind::EventsFolder:
			for (const EventInfo& event : metadata.GetEvents(schema))
				children.push_back({ Kind::Event, event.name, "" });
			break;
		default:
			for (const ColumnSummary& column : metadata.GetColumns(schema, name))
				children.push_back({ Kind::Column, column.name, column.dataType, column.isPrimaryKey });
			break;
	}
	return children;
}

} // namespace


// Draws the tree and handles mouse and keyboard. All rows have the same height, and only the visible ones are drawn.
class TreeCanvas : public BView {
public:
	explicit TreeCanvas(NavigatorView& navigator)
		:
		BView("tree", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE | B_FULL_UPDATE_ON_RESIZE),
		fNavigator(navigator)
	{
		SetViewUIColor(B_LIST_BACKGROUND_COLOR);
		SetExplicitMinSize(BSize(60, 60));
		SetExplicitPreferredSize(BSize(240, 300));
		SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
		font_height height;
		be_plain_font->GetHeight(&height);
		fAscent = std::ceil(height.ascent);
		fRowHeight = fAscent + std::ceil(height.descent) + 5;
	}

	const NavigatorNode* Selected() const { return fNavigator.fTree.Find(fSelectedId); }

	void Select(const NavigatorNode* node)
	{
		fSelectedId = node != nullptr ? node->id : 0;
		const int row = SelectedRow();
		if (row >= 0) {
			// Bring it into view
			const float top = row * fRowHeight;
			if (top < Bounds().top)
				ScrollTo(0, top);
			else if (top + fRowHeight > Bounds().bottom)
				ScrollTo(0, top + fRowHeight - Bounds().Height());
		}
		Invalidate();
	}

	void Draw(BRect updateRect) override
	{
		const std::vector<NavigatorTree::Row>& rows = fNavigator.fRows;
		SetLowUIColor(B_LIST_BACKGROUND_COLOR);
		if (rows.empty() && !fNavigator.fError.empty()) {
			SetHighColor(Colours::Error());
			DrawString(fNavigator.fError.c_str(), BPoint(8, fAscent + 6));
			return;
		}
		const int first = std::max(0, static_cast<int>(updateRect.top / fRowHeight));
		const int last = std::min(static_cast<int>(rows.size()) - 1, static_cast<int>(updateRect.bottom / fRowHeight));
		for (int i = first; i <= last; i++)
			DrawRow(rows[i], BRect(0, i * fRowHeight, Bounds().right, (i + 1) * fRowHeight - 1), updateRect);
	}

	void MouseDown(BPoint where) override
	{
		MakeFocus();
		int32 buttons = B_PRIMARY_MOUSE_BUTTON;
		int32 clicks = 1;
		if (BMessage* message = Window()->CurrentMessage()) {
			message->FindInt32("buttons", &buttons);
			message->FindInt32("clicks", &clicks);
		}
		const int index = static_cast<int>(where.y / fRowHeight);
		NavigatorNode* node = index >= 0 && index < static_cast<int>(fNavigator.fRows.size())
			? fNavigator.fRows[index].node : nullptr;
		if (node != nullptr)
			Select(node);

		if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
			if (fNavigator.onContextMenu)
				fNavigator.onContextMenu(node, ConvertToScreen(where));
			return;
		}
		if (node == nullptr)
			return;

		// The arrow opens and closes; a double click does the same, or opens an object
		const float arrowLeft = fNavigator.fRows[index].level * kLevelWidth;
		if (node->CanExpand() && where.x >= arrowLeft && where.x < arrowLeft + kLevelWidth + 4) {
			Toggle(*node);
			return;
		}
		if (clicks == 2) {
			Invoke(*node);
			return;
		}

		// The name can be dragged into the editor
		fDragStart = where;
		fIsDragPossible = !node->IsFolder();
		SetMouseEventMask(B_POINTER_EVENTS, 0);
	}

	void MouseMoved(BPoint where, uint32, const BMessage*) override
	{
		const NavigatorNode* node = Selected();
		if (!fIsDragPossible || node == nullptr
			|| std::abs(where.x - fDragStart.x) + std::abs(where.y - fDragStart.y) < 6) {
			return;
		}
		fIsDragPossible = false;
		const std::string name = SqlIdentifier::Quote(node->name);
		BMessage drag(B_MIME_DATA);
		drag.AddString(kDragMark, name.c_str());
		drag.AddData("text/plain", B_MIME_TYPE, name.data(), name.size());
		const BRect frame(0, 0, be_plain_font->StringWidth(name.c_str()) + 10, fRowHeight);
		DragMessage(&drag, frame.OffsetByCopy(where.x + 8, where.y));
	}

	void MouseUp(BPoint) override { fIsDragPossible = false; }

	void KeyDown(const char* bytes, int32 count) override
	{
		NavigatorNode* node = fNavigator.fTree.Find(fSelectedId);
		const int page = std::max(1, static_cast<int>(Bounds().Height() / fRowHeight) - 1);
		switch (bytes[0]) {
			case B_UP_ARROW:
				MoveSelection(-1);
				return;
			case B_DOWN_ARROW:
				MoveSelection(1);
				return;
			case B_PAGE_UP:
				MoveSelection(-page);
				return;
			case B_PAGE_DOWN:
				MoveSelection(page);
				return;
			case B_HOME:
				MoveSelection(-static_cast<int>(fNavigator.fRows.size()));
				return;
			case B_END:
				MoveSelection(static_cast<int>(fNavigator.fRows.size()));
				return;
			case B_RIGHT_ARROW:
				// Open it, or go to the first child
				if (node != nullptr && node->CanExpand() && !node->isExpanded)
					Toggle(*node);
				else if (node != nullptr && node->isExpanded)
					MoveSelection(1);
				return;
			case B_LEFT_ARROW:
				// Close it, or go to the parent
				if (node != nullptr && node->isExpanded)
					Toggle(*node);
				else if (node != nullptr && node->parent != nullptr)
					Select(node->parent);
				return;
			case B_ENTER:
				if (node != nullptr)
					Invoke(*node);
				return;
		}
		BView::KeyDown(bytes, count);
	}

	void MessageReceived(BMessage* message) override
	{
		if (message->what == B_COPY) {
			// The name, as it is written in SQL
			if (const NavigatorNode* node = Selected())
				CopyToClipboard(SqlIdentifier::QuoteIfNeeded(node->name));
			return;
		}
		BView::MessageReceived(message);
	}

	void MakeFocus(bool isFocused = true) override
	{
		BView::MakeFocus(isFocused);
		Invalidate();
	}

	void FrameResized(float, float) override { UpdateScrollBar(); }

	void RowsChanged()
	{
		UpdateScrollBar();
		Invalidate();
	}

private:
	int SelectedRow() const
	{
		const std::vector<NavigatorTree::Row>& rows = fNavigator.fRows;
		for (size_t i = 0; i < rows.size(); i++) {
			if (rows[i].node != nullptr && rows[i].node->id == fSelectedId)
				return static_cast<int>(i);
		}
		return -1;
	}

	void MoveSelection(int offset)
	{
		// Messages such as "Loading…" cannot be selected, so they are stepped over
		const std::vector<NavigatorTree::Row>& rows = fNavigator.fRows;
		if (rows.empty())
			return;
		const int last = static_cast<int>(rows.size()) - 1;
		const int step = offset < 0 ? -1 : 1;
		int row = std::clamp(SelectedRow() + offset, 0, last);
		while (row >= 0 && row <= last && rows[row].node == nullptr)
			row += step;
		if (row >= 0 && row <= last)
			Select(rows[row].node);
	}

	void Toggle(NavigatorNode& node)
	{
		fNavigator.fTree.SetExpanded(node, !node.isExpanded);
		fNavigator.UpdateRows();
	}

	void Invoke(NavigatorNode& node)
	{
		if (node.IsObject()) {
			if (fNavigator.onInvoked)
				fNavigator.onInvoked(node);
		} else if (node.CanExpand()) {
			Toggle(node);
		}
	}

	void UpdateScrollBar()
	{
		if (BScrollBar* bar = ScrollBar(B_VERTICAL)) {
			const float height = fNavigator.fRows.size() * fRowHeight;
			bar->SetRange(0, std::max(0.0f, height - Bounds().Height()));
			bar->SetProportion(height > 0 ? std::min(1.0f, Bounds().Height() / height) : 1);
			bar->SetSteps(fRowHeight, std::max(fRowHeight, Bounds().Height() - fRowHeight));
		}
	}

	void DrawRow(const NavigatorTree::Row& row, BRect frame, BRect updateRect)
	{
		const bool isSelected = row.node != nullptr && row.node->id == fSelectedId;
		const rgb_color background
			= ui_color(isSelected ? B_LIST_SELECTED_BACKGROUND_COLOR : B_LIST_BACKGROUND_COLOR);
		const rgb_color text = ui_color(isSelected ? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR);
		if (isSelected) {
			SetHighColor(background);
			FillRect(frame);
		}
		SetLowColor(background);

		// The arrow
		float x = row.level * kLevelWidth + 4;
		if (row.node != nullptr && row.node->CanExpand()) {
			const float top = frame.top + std::floor((fRowHeight - 10) / 2);
			BRect arrow(x, top, x + 9, top + 9);
			be_control_look->DrawArrowShape(this, arrow, updateRect, background,
				row.node->isExpanded ? BControlLook::B_DOWN_ARROW : BControlLook::B_RIGHT_ARROW, 0, B_DARKEN_4_TINT);
		}
		x += kLevelWidth;

		// The name. A primary key column is underlined, as in a diagram.
		const float baseline = frame.top + 2 + fAscent;
		SetFont(row.isBold ? be_bold_font : be_plain_font);
		SetHighColor(row.isError ? Colours::Error() : row.node == nullptr ? mix_color(background, text, 135) : text);
		const std::string name = OneLine(row.text, 300);
		DrawString(name.c_str(), BPoint(x, baseline));
		const float nameEnd = x + StringWidth(name.c_str());
		if (row.node != nullptr && row.node->isPrimaryKey)
			StrokeLine(BPoint(x, baseline + 2), BPoint(nameEnd, baseline + 2));

		// The detail behind it
		SetFont(be_plain_font);
		if (!row.detail.empty()) {
			SetHighColor(mix_color(background, text, 135));
			DrawString(row.detail.c_str(), BPoint(nameEnd + 8, baseline));
		}
	}

	NavigatorView& fNavigator;
	float fAscent;
	float fRowHeight;
	uint64_t fSelectedId = 0;
	BPoint fDragStart;
	bool fIsDragPossible = false;
};


// #pragma mark - NavigatorView


NavigatorView::NavigatorView(const std::shared_ptr<ServerConnection>& connection,
	const std::shared_ptr<TaskQueue>& tasks)
	:
	BGroupView("navigator", B_VERTICAL, 0),
	fConnection(connection),
	fTasks(tasks),
	fTree([this](const NavigatorNode& node) { Load(node); }),
	fFilter(new BTextControl("filter", "Filter:", "", nullptr)),
	fCanvas(new TreeCanvas(*this))
{
	fFilter->SetModificationMessage(new BMessage(kMessageFilterChanged));
	fFilter->SetToolTip("Shows the tables, views and other objects whose name contains this text, in the schemas that are open. "
		"Escape clears it.");
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(B_USE_SMALL_SPACING)
			.Add(fFilter)
		.End()
		.Add(new BScrollView("tree scroll", fCanvas, 0, false, true, B_FANCY_BORDER));
}


void
NavigatorView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fFilter->SetTarget(this);
	fFilter->TextView()->AddFilter(new ClearOnEscape(fFilter));
}


void
NavigatorView::MessageReceived(BMessage* message)
{
	if (message->what == kMessageFilterChanged) {
		fTree.SetFilter(NameFilter(fFilter->Text()));
		UpdateRows();
		return;
	}
	BGroupView::MessageReceived(message);
}


void
NavigatorView::Reload()
{
	fConnection->Ask<std::vector<SchemaInfo>>(fTasks, [](MetadataService& metadata) { return metadata.GetSchemas(); },
		[this](std::vector<SchemaInfo> schemas) {
			fError.clear();
			fTree.SetSchemas(schemas);
			UpdateRows();
		},
		[this](const std::string& error) {
			fError = error;
			UpdateRows();
		});
}


void
NavigatorView::Load(const NavigatorNode& node)
{
	using Children = std::vector<NavigatorTree::Child>;
	const uint64_t id = node.id;
	fConnection->Ask<Children>(fTasks,
		[kind = node.kind, schema = node.schema, name = node.name](MetadataService& metadata) {
			return ReadChildren(metadata, kind, schema, name);
		},
		[this, id](Children children) {
			fTree.SetChildren(id, children);
			UpdateRows();
		},
		[this, id](const std::string& error) {
			fTree.SetFailed(id, error);
			UpdateRows();
		});
}


void
NavigatorView::UpdateRows()
{
	fRows = fTree.Rows();
	fCanvas->RowsChanged();
}


const NavigatorNode*
NavigatorView::Selected() const
{
	return fCanvas->Selected();
}


void
NavigatorView::Select(const NavigatorNode* node)
{
	fCanvas->Select(node);
}

} // namespace spyhop
