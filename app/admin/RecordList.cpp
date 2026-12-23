#include "app/admin/RecordList.h"

#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <MenuItem.h>
#include <PopUpMenu.h>

#include <cstdlib>

#include "app/support/ClipboardText.h"
#include "app/support/Colours.h"
#include "app/support/ContextMenuFilter.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageInvoked = 'rinv';
constexpr uint32 kMessageSelected = 'rsel';

// Longer texts are shortened in the list; the full text is copied
constexpr size_t kMaxTextLength = 300;


// Sorts numbers by their value and other text by its letters
class RecordColumn : public BStringColumn {
public:
	explicit RecordColumn(const RecordList::Column& column)
		:
		BStringColumn(column.title, column.width, 30, 3000, B_TRUNCATE_END,
			column.isNumber ? B_ALIGN_RIGHT : B_ALIGN_LEFT)
	{
	}

	int CompareFields(BField* first, BField* second) override
	{
		const std::optional<double> left = NumberIn(first);
		const std::optional<double> right = NumberIn(second);
		if (left && right)
			return *left < *right ? -1 : *left > *right ? 1 : 0;

		// Numbers come first
		if (left.has_value() != right.has_value())
			return left ? -1 : 1;
		return BStringColumn::CompareFields(first, second);
	}

private:
	static std::optional<double>
	NumberIn(BField* field)
	{
		const char* text = static_cast<BStringField*>(field)->String();
		char* end = nullptr;
		const double number = std::strtod(text, &end);
		return end != text && *end == '\0' ? std::optional(number) : std::nullopt;
	}
};


BStringField*
FieldFor(const std::string& text)
{
	return new BStringField(OneLine(text, kMaxTextLength).c_str());
}

} // namespace


RecordList::RecordList(const char* name, const std::vector<Column>& columns)
	:
	BGroupView(name, B_VERTICAL, 0),
	fList(new BColumnListView("records", B_NAVIGABLE, B_FANCY_BORDER))
{
	for (size_t i = 0; i < columns.size(); i++)
		fList->AddColumn(new RecordColumn(columns[i]), static_cast<int32>(i));
	fList->SetSelectionMode(B_SINGLE_SELECTION_LIST);
	fList->SetSortColumn(fList->ColumnAt(static_cast<int32>(0)), false, true);
	fList->SetExplicitMinSize(BSize(100, 80));
	AddChild(fList);
}


void
RecordList::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fList->SetTarget(this);
	fList->SetInvocationMessage(new BMessage(kMessageInvoked));
	fList->SetSelectionMessage(new BMessage(kMessageSelected));
	if (fHasMenu)
		return;
	fHasMenu = true;
	fList->ScrollView()->AddFilter(new ContextMenuFilter([this](BPoint where, BPoint screenWhere) {
		if (BRow* row = fList->RowAt(where)) {
			fList->DeselectAll();
			fList->AddToSelection(row);
		}
		BPopUpMenu* menu = new BPopUpMenu("record", false, false);
		menu->AddItem(new BMenuItem("Copy", new BMessage(B_COPY)));
		menu->ItemAt(0)->SetEnabled(SelectedKey().has_value());
		menu->SetTargetForItems(this);
		menu->SetAsyncAutoDestruct(true);
		menu->Go(screenWhere, true, true, true);
	}));
}


void
RecordList::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageInvoked:
			if (onInvoked && SelectedKey())
				onInvoked();
			break;
		case kMessageSelected:
			if (onSelected)
				onSelected();
			break;
		case B_COPY:
			CopySelected();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
RecordList::SetRecords(const std::vector<Record>& records)
{
	const std::optional<std::string> selected = SelectedKey();
	std::map<std::string, std::vector<std::string>> old;
	old.swap(fRecords);
	for (const Record& record : records)
		fRecords[record.key] = record.cells;

	// Rows that are gone. BColumnListView leaves deleting them to the caller.
	for (const auto& [key, cells] : old) {
		if (fRecords.contains(key))
			continue;
		BRow* row = fRows.at(key);
		fList->RemoveRow(row);
		delete row;
		fRows.erase(key);
	}

	// Changed rows and new ones
	for (const auto& [key, cells] : fRecords) {
		const auto known = old.find(key);
		if (known == old.end()) {
			BRow* row = new BRow();
			for (size_t i = 0; i < cells.size(); i++)
				row->SetField(FieldFor(cells[i]), static_cast<int32>(i));
			fList->AddRow(row);
			fRows[key] = row;
		} else if (known->second != cells) {
			BRow* row = fRows.at(key);
			for (size_t i = 0; i < cells.size(); i++) {
				if (known->second[i] != cells[i])
					row->SetField(FieldFor(cells[i]), static_cast<int32>(i));
			}

			// This also moves the row to its new place
			fList->UpdateRow(row);
		}
	}
	if (selected && !fRecords.contains(*selected) && onSelected)
		onSelected();
}


std::optional<std::string>
RecordList::SelectedKey() const
{
	const BRow* selected = fList->CurrentSelection();
	for (const auto& [key, row] : fRows) {
		if (row == selected)
			return key;
	}
	return std::nullopt;
}


void
RecordList::Select(const std::string& key)
{
	const auto found = fRows.find(key);
	if (found == fRows.end())
		return;
	fList->DeselectAll();
	fList->SetFocusRow(found->second, true);
	fList->ScrollTo(found->second);
	if (onSelected)
		onSelected();
}


void
RecordList::CopySelected()
{
	const std::optional<std::string> key = SelectedKey();
	if (!key)
		return;
	std::string text;
	for (const std::string& cell : fRecords.at(*key))
		text += (text.empty() ? "" : "\t") + cell;
	CopyToClipboard(text);
}

} // namespace spyhop
