#pragma once

#include <GroupView.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/model/StatementResult.h"
#include "core/store/QueryHistoryStore.h"

class BColumnListView;

namespace spyhop {

// The Output tab: what was run since the connection was opened, and how it went. The newest entry is at the bottom.
class OutputView : public BGroupView {
public:
	struct Entry {
		std::string action;
		std::string message;
		std::optional<Seconds> duration;
		bool isError = false;
	};

	OutputView();

	void Add(const Entry& entry);
	const std::vector<Entry>& Entries() const { return fEntries; }

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	void CopySelected();
	void Clear();

	std::vector<Entry> fEntries;
	BColumnListView* fList;
};


// The History tab: the statements that were run on this connection, also in earlier sessions. The newest is at the top.
class HistoryView : public BGroupView {
public:
	HistoryView(const std::string& connectionId);

	// The user wants to use a statement again
	std::function<void(const std::string& sql)> onInvoked;

	void Add(const QueryHistoryEntry& entry);

	// The statement of a row, for the menu and the tests
	const std::vector<QueryHistoryEntry>& Entries() const { return fEntries; }

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	const QueryHistoryEntry* Selected() const;
	void AddRow(const QueryHistoryEntry& entry, int index);
	void Clear();

	const std::string fConnectionId;
	// Newest first, like the rows
	std::vector<QueryHistoryEntry> fEntries;
	BColumnListView* fList;
};

} // namespace spyhop
