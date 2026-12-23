#include "app/workspace/LogViews.h"

#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <PopUpMenu.h>

#include <cstdio>
#include <ctime>

#include "app/AppServices.h"
#include "app/support/ClipboardText.h"
#include "app/support/Colours.h"
#include "app/support/ContextMenuFilter.h"
#include "app/support/Question.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageCopy = 'lcpy';
constexpr uint32 kMessageClear = 'lclr';
constexpr uint32 kMessageInvoked = 'linv';

// Older entries leave the lists
constexpr size_t kMaxEntries = 1000;

// Longer texts are shortened in the lists; the full text is copied
constexpr size_t kMaxTextLength = 300;


// The local date and time. Today's times are shown without the date.
std::string
LocalTimeText(std::chrono::system_clock::time_point time)
{
	const std::time_t value = std::chrono::system_clock::to_time_t(time);
	const std::time_t now = std::time(nullptr);
	std::tm local{};
	std::tm today{};
	localtime_r(&value, &local);
	localtime_r(&now, &today);
	const bool isToday = local.tm_year == today.tm_year && local.tm_yday == today.tm_yday;
	char text[40];
	std::strftime(text, sizeof(text), isToday ? "%H:%M:%S" : "%Y-%m-%d %H:%M", &local);
	return text;
}


std::string
DurationText(double seconds)
{
	char text[40];
	std::snprintf(text, sizeof(text), "%.3f s", seconds);
	return text;
}


// A menu for the selected row
void
ShowListMenu(BView* target, BPoint screenWhere, bool hasSelection, const char* useLabel)
{
	BPopUpMenu* menu = new BPopUpMenu("log", false, false);
	if (useLabel != nullptr)
		menu->AddItem(new BMenuItem(useLabel, new BMessage(kMessageInvoked)));
	menu->AddItem(new BMenuItem("Copy", new BMessage(kMessageCopy)));
	for (int32 i = 0; i < menu->CountItems(); i++)
		menu->ItemAt(i)->SetEnabled(hasSelection);
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem("Clear", new BMessage(kMessageClear)));
	menu->SetTargetForItems(target);
	menu->SetAsyncAutoDestruct(true);
	menu->Go(screenWhere, true, true, true);
}


BRow*
RowOf(const std::vector<std::string>& texts)
{
	BRow* row = new BRow();
	for (size_t i = 0; i < texts.size(); i++)
		row->SetField(new BStringField(texts[i].c_str()), static_cast<int32>(i));
	return row;
}


// Removes a row and deletes it, which BColumnListView leaves to the caller
void
DeleteRow(BColumnListView* list, int32 index)
{
	BRow* row = list->RowAt(index);
	list->RemoveRow(row);
	delete row;
}

} // namespace


// #pragma mark - OutputView


OutputView::OutputView()
	:
	BGroupView("output", B_VERTICAL, 0),
	fList(new BColumnListView("output list", B_NAVIGABLE, B_NO_BORDER))
{
	fList->AddColumn(new BStringColumn("Time", 90, 40, 300, B_TRUNCATE_END), 0);
	fList->AddColumn(new BStringColumn("", 26, 26, 40, B_TRUNCATE_END), 1);
	fList->AddColumn(new BStringColumn("Statement", 420, 60, 2000, B_TRUNCATE_END), 2);
	fList->AddColumn(new BStringColumn("Message", 480, 60, 3000, B_TRUNCATE_END), 3);
	fList->AddColumn(new BStringColumn("Duration", 90, 40, 200, B_TRUNCATE_END, B_ALIGN_RIGHT), 4);
	fList->SetSortingEnabled(false);
	AddChild(fList);
}


void
OutputView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fList->ScrollView()->AddFilter(new ContextMenuFilter([this](BPoint where, BPoint screenWhere) {
		if (BRow* row = fList->RowAt(where)) {
			fList->DeselectAll();
			fList->AddToSelection(row);
		}
		ShowListMenu(this, screenWhere, fList->CurrentSelection() != nullptr, nullptr);
	}));
}


void
OutputView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageCopy:
		case B_COPY:
			CopySelected();
			break;
		case kMessageClear:
			Clear();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
OutputView::Add(const Entry& entry)
{
	if (fEntries.size() >= kMaxEntries) {
		fEntries.erase(fEntries.begin());
		DeleteRow(fList, 0);
	}
	fEntries.push_back(entry);
	BRow* row = RowOf({ LocalTimeText(std::chrono::system_clock::now()), entry.isError ? "✗" : "✓",
		OneLine(entry.action, kMaxTextLength), OneLine(entry.message, kMaxTextLength),
		entry.duration ? DurationText(entry.duration->count()) : "" });
	fList->AddRow(row);
	fList->ScrollTo(row);
}


void
OutputView::CopySelected()
{
	std::string text;
	for (BRow* row = fList->CurrentSelection(); row != nullptr; row = fList->CurrentSelection(row)) {
		const Entry& entry = fEntries[fList->IndexOf(row)];
		text += (text.empty() ? "" : "\n") + entry.action + "\n" + entry.message;
	}
	if (!text.empty())
		CopyToClipboard(text);
}


void
OutputView::Clear()
{
	fEntries.clear();
	fList->Clear();
}


// #pragma mark - HistoryView


HistoryView::HistoryView(const std::string& connectionId)
	:
	BGroupView("history", B_VERTICAL, 0),
	fConnectionId(connectionId),
	fList(new BColumnListView("history list", B_NAVIGABLE, B_NO_BORDER))
{
	fList->AddColumn(new BStringColumn("Time", 140, 40, 300, B_TRUNCATE_END), 0);
	fList->AddColumn(new BStringColumn("", 26, 26, 40, B_TRUNCATE_END), 1);
	fList->AddColumn(new BStringColumn("Statement", 700, 60, 3000, B_TRUNCATE_END), 2);
	fList->AddColumn(new BStringColumn("Schema", 140, 40, 500, B_TRUNCATE_END), 3);
	fList->AddColumn(new BStringColumn("Duration", 90, 40, 200, B_TRUNCATE_END, B_ALIGN_RIGHT), 4);
	fList->SetSortingEnabled(false);
	fList->SetSelectionMode(B_SINGLE_SELECTION_LIST);
	AddChild(fList);

	fEntries = AppServices::Get().history.Load(connectionId);
	for (size_t i = 0; i < fEntries.size(); i++)
		AddRow(fEntries[i], static_cast<int>(i));
}


void
HistoryView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fList->SetTarget(this);
	fList->SetInvocationMessage(new BMessage(kMessageInvoked));
	fList->ScrollView()->AddFilter(new ContextMenuFilter([this](BPoint where, BPoint screenWhere) {
		if (BRow* row = fList->RowAt(where)) {
			fList->DeselectAll();
			fList->AddToSelection(row);
		}
		ShowListMenu(this, screenWhere, Selected() != nullptr, "Add to the SQL tab");
	}));
}


void
HistoryView::MessageReceived(BMessage* message)
{
	const QueryHistoryEntry* selected = Selected();
	switch (message->what) {
		case kMessageInvoked:
			if (selected != nullptr && onInvoked)
				onInvoked(selected->sql);
			break;
		case kMessageCopy:
		case B_COPY:
			if (selected != nullptr)
				CopyToClipboard(selected->sql);
			break;
		case kMessageClear:
			Clear();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
HistoryView::Add(const QueryHistoryEntry& entry)
{
	AppServices::Get().history.Append(fConnectionId, entry);
	if (fEntries.size() >= kMaxEntries) {
		fEntries.pop_back();
		DeleteRow(fList, fList->CountRows() - 1);
	}
	fEntries.insert(fEntries.begin(), entry);
	AddRow(entry, 0);
}


const QueryHistoryEntry*
HistoryView::Selected() const
{
	BRow* row = fList->CurrentSelection();
	return row != nullptr ? &fEntries[fList->IndexOf(row)] : nullptr;
}


void
HistoryView::AddRow(const QueryHistoryEntry& entry, int index)
{
	fList->AddRow(RowOf({ LocalTimeText(entry.time), entry.succeeded ? "✓" : "✗", OneLine(entry.sql, kMaxTextLength),
		entry.schema.value_or(""), DurationText(entry.durationMs / 1000.0) }), index);
}


void
HistoryView::Clear()
{
	if (!Question::Confirm("Clear History", "Delete the history of this connection? This cannot be undone.", "Delete"))
		return;
	AppServices::Get().history.Clear(fConnectionId);
	fEntries.clear();
	fList->Clear();
}

} // namespace spyhop
