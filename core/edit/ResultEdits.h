#pragma once

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "core/edit/EditStatement.h"
#include "core/edit/EditableResult.h"
#include "core/model/ResultSet.h"

namespace spyhop {

// The rows of a result together with the edits the user made and has not applied yet. The rows that were read never
// change; the edits lie on top of them, and new rows follow behind them.
class ResultEdits {
public:
	enum class RowState {
		Unchanged,
		Modified,
		Added,
		Deleted
	};

	explicit ResultEdits(std::shared_ptr<ResultSet> result);

	// ---- Rows ----

	// The rows as they were read
	const std::shared_ptr<ResultSet>& Result() const { return fResult; }
	const std::vector<ResultColumn>& Columns() const { return fResult->Columns(); }
	int RowCount() const { return fResult->RowCount() + static_cast<int>(fAdded.size()); }

	// The value with the edits. It is valid until the next edit.
	CellValue Cell(int row, int column) const;
	RowState StateOf(int row) const;
	bool IsCellChanged(int row, int column) const;

	// ---- What can be edited ----

	// A new result is read-only until its plan is known
	void SetPlan(EditableResult plan) { fPlan = std::move(plan); }
	const EditableResult& Plan() const { return fPlan; }

	// Binary values cannot be typed
	bool IsColumnEditable(int column) const;
	bool IsCellEditable(int row, int column) const;

	// ---- Edits. A cell that cannot be edited is left alone. ----

	// Returns why the text cannot be a value of the column. A value typed back to what it was is no edit any more.
	std::optional<std::string> SetText(int row, int column, const std::string& text);
	void SetNull(int row, int column);

	// Adds an empty row at the end and gives its number
	int AddRow();

	// New rows disappear, which changes the numbers of those behind them. The others are only marked.
	void DeleteRows(const std::vector<int>& rows);

	void Revert();

	// The edits were applied: they stay on screen, but cannot be applied a second time, and the result is read-only from
	// now on, with this reason
	void Accept(const std::string& readOnlyReason);

	// How many rows have edits
	int PendingCount() const;

	// The statements for all edits. Rows are deleted first and added last, so a key that is given up can be used again.
	std::vector<EditStatement> Statements() const;

private:
	using Value = std::optional<std::string>;

	bool IsAdded(int row) const { return row >= fResult->RowCount(); }
	void SetValue(int row, int column, Value value);
	EditStatements::RowValues Original(int row) const;
	EditStatements::RowValues Current(int row) const;

	const std::shared_ptr<ResultSet> fResult;
	EditableResult fPlan;

	// Row, column and new value, for the rows that were read
	std::map<int, std::map<int, Value>> fChanges;
	std::set<int> fDeleted;
	std::vector<std::vector<Value>> fAdded;
	bool fIsAccepted = false;
};

} // namespace spyhop
