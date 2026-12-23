#pragma once

#include <GroupView.h>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

class BColumnListView;
class BRow;

namespace spyhop {

// A list with columns whose content is read again and again. Rows are recognised by a key, so the selection, the place in
// the list and the order the user chose stay when the content changes. A click on a title sorts; numbers sort as numbers.
class RecordList : public BGroupView {
public:
	struct Column {
		const char* title;
		float width;
		bool isNumber = false;
	};

	struct Record {
		std::string key;
		std::vector<std::string> cells;
	};

	RecordList(const char* name, const std::vector<Column>& columns);

	// A double click or the Enter key on a row
	std::function<void()> onInvoked;
	std::function<void()> onSelected;

	void SetRecords(const std::vector<Record>& records);

	// The records as they are shown now, sorted by key
	const std::map<std::string, std::vector<std::string>>& Records() const { return fRecords; }

	std::optional<std::string> SelectedKey() const;
	void Select(const std::string& key);

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	void CopySelected();

	BColumnListView* fList;
	bool fHasMenu = false;
	std::map<std::string, std::vector<std::string>> fRecords;
	std::map<std::string, BRow*> fRows;
};

} // namespace spyhop
