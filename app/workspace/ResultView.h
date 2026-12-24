#pragma once

#include <GroupView.h>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "core/edit/EditableResult.h"
#include "core/export/ResultExporter.h"
#include "core/model/ResultSet.h"
#include "core/model/StatementResult.h"
#include "core/text/TextSearch.h"

class BButton;
class BCheckBox;
class BStringView;
class BTextControl;

namespace spyhop {

class FindBar;
class ResultGrid;

// The content of a result tab: a line about editing with its buttons, the find bar, the grid, and a line about the rows and
// the selection with the filter for the columns
class ResultView : public BGroupView {
public:
	ResultView(const std::shared_ptr<ResultSet>& result, const std::string& sql);

	// The user wants to save the edits
	std::function<void()> onApply;

	// The user wants the rows in a file
	std::function<void(ResultExporter::Format format)> onExport;

	// Shows the rows that arrived since the last call
	void Update();

	// The statement has ended, with success, an error or Stop
	void Finish(const StatementResult& result);

	// The rows are not from a statement that ran, but from the last time the app was open
	void SetRestored(std::chrono::system_clock::time_point readTime);

	// All rows have arrived, or no more will
	bool IsFinished() const { return fIsFinished; }
	std::chrono::system_clock::time_point ReadTime() const { return fReadTime; }

	// ---- Editing ----

	// Says whether the rows can be edited, once that is known
	void SetPlan(EditableResult plan);

	// Nothing can be edited while the edits are being saved
	void SetLocked(bool isLocked);

	// How many rows have edits that are not saved
	int PendingCount() const;

	// The line above the grid: the table, or why its rows cannot be edited
	const std::string& EditInfo() const { return fEditInfo; }

	// ---- Finding cells and columns ----

	// Opens the find bar, or goes back to it
	void OpenFind();
	void StepFind(bool isForward);
	FindBar* Bar() const { return fFindBar; }

	// Puts the caret into the box for the column names
	void FocusFilter();

	// The filter and the find bar, to go on with them in the result of the next run
	struct Look {
		std::string filterText;
		bool isOnlyMatching = true;
		std::string findText;
		TextSearch::Options findOptions;
		bool isFindOpen = false;
	};
	Look CurrentLook() const;
	void SetLook(const Look& look);

	// Shows the whole value of a cell in a window. The user can change it when the cell can be edited.
	void ShowValue(int row, int column);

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
	void ShowExportMenu();
	void UpdateSummary();
	void UpdateFilter();
	void CloseFind();
	void UpdateEditing();
	void SetEditInfo(const std::string& text);

	const std::shared_ptr<ResultSet> fResult;
	const std::string fSql;
	bool fIsFinished = false;
	bool fIsLocked = false;
	std::chrono::system_clock::time_point fReadTime;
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
	FindBar* fFindBar;
	BButton* fExportButton;
	BStringView* fSummaryView;
	BTextControl* fFilterBox;
	BCheckBox* fOnlyMatchingBox;
	BButton* fPreviousColumnButton;
	BButton* fNextColumnButton;
	BStringView* fFilterStatus;
};

} // namespace spyhop
