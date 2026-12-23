#include "app/snippets/SnippetsView.h"

#include <Button.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <TextControl.h>
#include <Window.h>

#include <algorithm>

#include "app/AppServices.h"
#include "app/snippets/SnippetWindow.h"
#include "app/support/ContextMenuFilter.h"
#include "app/support/Question.h"
#include "app/support/ViewTools.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageSearch = 'nsch';
constexpr uint32 kMessageTag = 'ntag';
constexpr uint32 kMessageSelected = 'nsel';
constexpr uint32 kMessageInsert = 'nins';
constexpr uint32 kMessageNewTab = 'ntab';
constexpr uint32 kMessageAdd = 'nadd';
constexpr uint32 kMessageEdit = 'nedt';
constexpr uint32 kMessageDelete = 'ndel';

const char* const kTitle = "Snippets";


SnippetLibrary&
Library()
{
	return AppServices::Get().snippets;
}

} // namespace


SnippetsView::SnippetsView()
	:
	BGroupView("snippets", B_VERTICAL, 0),
	fSearchBox(new BTextControl("search", "Search:", "", nullptr)),
	fTagMenu(new BPopUpMenu("tags")),
	fTagField(new BMenuField("tag", "Tag:", fTagMenu)),
	fList(new BColumnListView("snippet list", 0, B_FANCY_BORDER)),
	fInsertButton(new BButton("insert", "Insert", new BMessage(kMessageInsert))),
	fNewTabButton(new BButton("new tab", "New tab", new BMessage(kMessageNewTab))),
	fAddButton(new BButton("add", "Add…", new BMessage(kMessageAdd))),
	fEditButton(new BButton("edit", "Edit…", new BMessage(kMessageEdit))),
	fDeleteButton(new BButton("delete", "Delete", new BMessage(kMessageDelete)))
{
	fSearchBox->SetModificationMessage(new BMessage(kMessageSearch));
	fSearchBox->SetToolTip("Finds text in the names and in the SQL");
	fInsertButton->SetToolTip("Puts the SQL at the caret. It is not run.");
	fNewTabButton->SetToolTip("Opens the SQL in a new tab. It is not run.");

	fList->AddColumn(new BStringColumn("Name", 100, 40, 600, B_TRUNCATE_END), 0);
	fList->AddColumn(new BStringColumn("Tag", 55, 30, 300, B_TRUNCATE_END), 1);
	fList->AddColumn(new BStringColumn("SQL", 220, 40, 2000, B_TRUNCATE_END), 2);
	fList->SetSortingEnabled(false);
	fList->SetSelectionMode(B_SINGLE_SELECTION_LIST);

	// The panel can be made narrow
	for (BView* view : { static_cast<BView*>(fInsertButton), static_cast<BView*>(fNewTabButton),
			static_cast<BView*>(fAddButton), static_cast<BView*>(fEditButton), static_cast<BView*>(fDeleteButton),
			static_cast<BView*>(fSearchBox), static_cast<BView*>(fTagField), static_cast<BView*>(fList) }) {
		view->SetExplicitMinSize(BSize(20, B_SIZE_UNSET));
	}
	BLayoutBuilder::Group<>(this, B_VERTICAL, 4)
		.SetInsets(4)
		.Add(fSearchBox)
		.Add(fTagField)
		.Add(fList, 1)
		.AddGroup(B_HORIZONTAL, 4)
			.Add(fInsertButton)
			.Add(fNewTabButton)
		.End()
		.AddGroup(B_HORIZONTAL, 4)
			.Add(fAddButton)
			.Add(fEditButton)
			.Add(fDeleteButton)
		.End();

	Library().AddListener(this, [this] { LibraryChanged(); });
	LibraryChanged();
}


SnippetsView::~SnippetsView()
{
	Library().RemoveListener(this);
}


void
SnippetsView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	for (BButton* button : { fInsertButton, fNewTabButton, fAddButton, fEditButton, fDeleteButton })
		button->SetTarget(this);
	fSearchBox->SetTarget(this);
	fTagMenu->SetTargetForItems(this);
	fList->SetTarget(this);
	fList->SetSelectionMessage(new BMessage(kMessageSelected));
	fList->SetInvocationMessage(new BMessage(kMessageInsert));
	fList->ScrollView()->AddFilter(new ContextMenuFilter([this](BPoint where, BPoint screenWhere) {
		fList->DeselectAll();
		if (BRow* row = fList->RowAt(where))
			fList->AddToSelection(row);
		ShowMenu(screenWhere);
	}));

	// Escape clears the search
	fSearchBox->TextView()->AddFilter(new KeyFilter([this](char key, bool) {
		if (key != B_ESCAPE || fSearchBox->TextLength() == 0)
			return false;
		fSearchBox->SetText("");
		ShowList();
		return true;
	}));
}


void
SnippetsView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageSearch:
			ShowList();
			break;
		case kMessageTag: {
			const char* tag = "";
			message->FindString("tag", &tag);
			fTag = tag;
			ShowList();
			break;
		}
		case kMessageSelected:
			UpdateButtons();
			break;
		case kMessageInsert:
			InsertSelected();
			break;
		case kMessageNewTab:
			if (const std::optional<Snippet> snippet = Selected(); snippet && onOpenInNewTab)
				onOpenInNewTab(snippet->content);
			break;
		case kMessageAdd:
			Add();
			break;
		case kMessageEdit:
			EditSelected();
			break;
		case kMessageDelete:
			DeleteSelected();
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


std::optional<Snippet>
SnippetsView::Selected() const
{
	BRow* row = fList->CurrentSelection();
	return row != nullptr ? std::optional(fShown[fList->IndexOf(row)]) : std::nullopt;
}


void
SnippetsView::Select(const std::string& id)
{
	fList->DeselectAll();
	for (size_t i = 0; i < fShown.size(); i++) {
		if (fShown[i].id != id)
			continue;
		BRow* row = fList->RowAt(static_cast<int32>(i));
		fList->SetFocusRow(row, true);
		fList->ScrollTo(row);
	}
	UpdateButtons();
}


void
SnippetsView::SetFilter(const std::string& text, const std::string& tag)
{
	fSearchBox->SetText(text.c_str());
	fTag = tag;
	ShowTags();
	ShowList();
}


// #pragma mark - Commands


void
SnippetsView::Add()
{
	std::optional<Snippet> snippet = SnippetWindow::Edit(Window(), "New Snippet", Snippet(), Library().Tags());
	if (!snippet)
		return;
	Save(*snippet);

	// A search or tag that hides the new snippet ends
	const auto isShown = [&] {
		return std::any_of(fShown.begin(), fShown.end(), [&](const Snippet& shown) { return shown.id == snippet->id; });
	};
	if (!isShown())
		SetFilter("", "");
	Select(snippet->id);
}


void
SnippetsView::EditSelected()
{
	const std::optional<Snippet> selected = Selected();
	if (!selected)
		return;
	std::optional<Snippet> snippet = SnippetWindow::Edit(Window(), "Edit Snippet", *selected, Library().Tags());
	if (snippet)
		Save(*snippet);
}


void
SnippetsView::DeleteSelected()
{
	const std::optional<Snippet> snippet = Selected();
	if (!snippet || !Question::Confirm("Delete Snippet", "Delete the snippet \"" + snippet->name + "\"?", "Delete"))
		return;
	if (!Library().Remove(snippet->id))
		Question::Warn(kTitle, "The snippets file could not be written, so the snippet will be back when you start Spyhop again.");
}


void
SnippetsView::Save(Snippet& snippet)
{
	if (!Library().Save(snippet)) {
		Question::Warn(kTitle, "The snippets file could not be written. The snippet is there until you quit Spyhop, but will be "
			"lost then.");
	}
}


void
SnippetsView::InsertSelected()
{
	if (const std::optional<Snippet> snippet = Selected(); snippet && onInsert)
		onInsert(snippet->content);
}


// #pragma mark - What is shown


void
SnippetsView::LibraryChanged()
{
	ShowTags();
	ShowList();
}


void
SnippetsView::ShowTags()
{
	// A tag that no snippet has any more is no filter
	const std::vector<std::string> tags = Library().Tags();
	const auto chosen = std::find_if(tags.begin(), tags.end(),
		[this](const std::string& tag) { return Ascii::EqualsIgnoreCase(tag, fTag); });
	fTag = chosen != tags.end() ? *chosen : "";

	fTagMenu->RemoveItems(0, fTagMenu->CountItems(), true);
	const auto add = [this](const std::string& label, const std::string& tag) {
		BMessage* message = new BMessage(kMessageTag);
		message->AddString("tag", tag.c_str());
		BMenuItem* item = new BMenuItem(label.c_str(), message);
		fTagMenu->AddItem(item);
		item->SetMarked(tag == fTag);
	};
	add("All tags", "");
	if (!tags.empty())
		fTagMenu->AddSeparatorItem();
	for (const std::string& tag : tags)
		add(tag, tag);
	fTagMenu->SetTargetForItems(this);
}


void
SnippetsView::ShowList()
{
	// The selected snippet stays selected
	const std::optional<Snippet> selected = Selected();
	fList->Clear();
	fShown = Library().Find(fSearchBox->Text(), fTag);
	for (const Snippet& snippet : fShown) {
		BRow* row = new BRow();
		row->SetField(new BStringField(snippet.name.c_str()), 0);
		row->SetField(new BStringField(snippet.tag.c_str()), 1);
		row->SetField(new BStringField(snippet.Preview().c_str()), 2);
		fList->AddRow(row);
	}
	Select(selected ? selected->id : "");
}


void
SnippetsView::UpdateButtons()
{
	const bool hasSelection = fList->CurrentSelection() != nullptr;
	for (BButton* button : { fInsertButton, fNewTabButton, fEditButton, fDeleteButton })
		button->SetEnabled(hasSelection);
}


void
SnippetsView::ShowMenu(BPoint screenWhere)
{
	BPopUpMenu* menu = new BPopUpMenu("snippet", false, false);
	menu->AddItem(new BMenuItem("Insert at the caret", new BMessage(kMessageInsert)));
	menu->AddItem(new BMenuItem("Open in a new SQL tab", new BMessage(kMessageNewTab)));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem("Edit…", new BMessage(kMessageEdit)));
	menu->AddItem(new BMenuItem("Delete…", new BMessage(kMessageDelete)));
	for (int32 i = 0; i < menu->CountItems(); i++)
		menu->ItemAt(i)->SetEnabled(fList->CurrentSelection() != nullptr);
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem("Add…", new BMessage(kMessageAdd)));
	menu->SetTargetForItems(this);
	menu->SetAsyncAutoDestruct(true);
	menu->Go(screenWhere, true, true, true);
}

} // namespace spyhop
