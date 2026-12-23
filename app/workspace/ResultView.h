#pragma once

#include <GroupView.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "core/edit/EditableResult.h"
#include "core/model/ResultSet.h"
#include "core/model/StatementResult.h"

class BButton;
class BStringView;

namespace spyhop {

class ResultGrid;

// The content of a result tab: a line about editing with its buttons, the grid, and a line about the rows and the selection
class ResultView : public BGroupView {
public:
	ResultView(const std::shared_ptr<ResultSet>& result, const std::string& sql);

	// The user wants to save the edits
	std::function<void()> onApply;

	// Shows the rows that arrived since the last call
	void Update();

	// The statement has ended, with success, an error or Stop
	void Finish(const StatementResult& result);

	// ---- Editing ----

	// Says whether the rows can be edited, once that is known
	void SetPlan(EditableResult plan);

	// Nothing can be edited while the edits are being saved
	void SetLocked(bool isLocked);

	// How many rows have edits that are not saved
	int PendingCount() const;

	// The line above the grid: the table, or why its rows cannot be edited
	const std::string& EditInfo() const { return fEditInfo; }

	ResultGrid* Grid() const { return fGrid; }
	const std::shared_ptr<ResultSet>& Result() const { return fResult; }
	const std::string& Sql() const { return fSql; }

	// A kept result stays when the next script runs
	bool isKept = false;

	// The session's schema when the statement ran, to run it again in the same one
	std::optional<std::string> schema;

	// The line below the grid
	const std::string& Summary() const { return fSummary; }

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;

private:
	void UpdateSummary();
	void UpdateEditing();
	void SetEditInfo(const std::string& text);

	const std::shared_ptr<ResultSet> fResult;
	const std::string fSql;
	bool fIsFinished = false;
	bool fIsLocked = false;
	std::string fTimes;
	std::string fSummary;
	std::string fEditInfo;
	ResultGrid* fGrid;
	BStringView* fEditInfoView;
	BGroupView* fEditButtons;
	BButton* fAddButton;
	BButton* fDeleteButton;
	BButton* fDiscardButton;
	BButton* fApplyButton;
	BStringView* fSummaryView;
};

} // namespace spyhop
