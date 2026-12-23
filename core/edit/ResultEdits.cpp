#include "core/edit/ResultEdits.h"

#include <algorithm>
#include <functional>

namespace spyhop {

ResultEdits::ResultEdits(std::shared_ptr<ResultSet> result)
	:
	fResult(std::move(result)),
	fPlan(EditableResult::ReadOnly("the rows are still arriving"))
{
}


CellValue
ResultEdits::Cell(int row, int column) const
{
	if (IsAdded(row))
		return fAdded[row - fResult->RowCount()][column];
	if (const auto changes = fChanges.find(row); changes != fChanges.end()) {
		if (const auto change = changes->second.find(column); change != changes->second.end())
			return change->second;
	}
	return fResult->Cell(row, column);
}


ResultEdits::RowState
ResultEdits::StateOf(int row) const
{
	if (fIsAccepted)
		return RowState::Unchanged;
	if (IsAdded(row))
		return RowState::Added;
	if (fDeleted.contains(row))
		return RowState::Deleted;
	return fChanges.contains(row) ? RowState::Modified : RowState::Unchanged;
}


bool
ResultEdits::IsCellChanged(int row, int column) const
{
	const auto changes = fChanges.find(row);
	return !fIsAccepted && changes != fChanges.end() && changes->second.contains(column);
}


bool
ResultEdits::IsColumnEditable(int column) const
{
	return fPlan.IsEditable() && fPlan.targetColumns[column] && Columns()[column].kind != ValueKind::Binary;
}


bool
ResultEdits::IsCellEditable(int row, int column) const
{
	return row >= 0 && row < RowCount() && column >= 0 && column < fResult->ColumnCount() && IsColumnEditable(column)
		&& StateOf(row) != RowState::Deleted;
}


std::optional<std::string>
ResultEdits::SetText(int row, int column, const std::string& text)
{
	if (!IsCellEditable(row, column))
		return std::nullopt;
	CellInput::Parsed parsed = CellInput::Parse(text, Columns()[column]);
	if (!parsed.error)
		SetValue(row, column, std::move(parsed.value));
	return parsed.error;
}


void
ResultEdits::SetNull(int row, int column)
{
	if (IsCellEditable(row, column))
		SetValue(row, column, std::nullopt);
}


void
ResultEdits::SetValue(int row, int column, Value value)
{
	if (IsAdded(row)) {
		fAdded[row - fResult->RowCount()][column] = std::move(value);
		return;
	}

	// The text decides, so the bytes of a BIT count as the same with and without zeros in front
	const ResultColumn& info = Columns()[column];
	const CellValue original = fResult->Cell(row, column);
	const bool isSame = original.has_value() == value.has_value()
		&& CellInput::EditText(original, info) == CellInput::EditText(value, info);
	if (!isSame) {
		fChanges[row][column] = std::move(value);
	} else if (const auto changes = fChanges.find(row); changes != fChanges.end()) {
		changes->second.erase(column);
		if (changes->second.empty())
			fChanges.erase(changes);
	}
}


int
ResultEdits::AddRow()
{
	fAdded.emplace_back(fResult->ColumnCount());
	return RowCount() - 1;
}


void
ResultEdits::DeleteRows(const std::vector<int>& rows)
{
	if (!fPlan.IsEditable())
		return;

	// From the last one, so the numbers of the others stay right
	std::vector<int> ordered = rows;
	std::sort(ordered.begin(), ordered.end(), std::greater<int>());
	ordered.erase(std::unique(ordered.begin(), ordered.end()), ordered.end());
	for (const int row : ordered) {
		if (IsAdded(row))
			fAdded.erase(fAdded.begin() + (row - fResult->RowCount()));
		else
			fDeleted.insert(row);
	}
}


void
ResultEdits::Revert()
{
	fChanges.clear();
	fDeleted.clear();
	fAdded.clear();
}


void
ResultEdits::Accept(const std::string& readOnlyReason)
{
	fIsAccepted = true;
	fPlan = EditableResult::ReadOnly(readOnlyReason);
}


int
ResultEdits::PendingCount() const
{
	if (fIsAccepted)
		return 0;

	// A row that was edited and then deleted counts once
	const auto modified = std::count_if(fChanges.begin(), fChanges.end(),
		[this](const auto& change) { return !fDeleted.contains(change.first); });
	return static_cast<int>(modified + fDeleted.size() + fAdded.size());
}


std::vector<EditStatement>
ResultEdits::Statements() const
{
	std::vector<EditStatement> statements;
	if (fIsAccepted)
		return statements;
	for (const int row : fDeleted)
		statements.push_back(EditStatements::Delete(fPlan, Columns(), Original(row)));
	for (const auto& [row, changes] : fChanges) {
		if (fDeleted.contains(row))
			continue;
		if (std::optional<EditStatement> update = EditStatements::Update(fPlan, Columns(), Original(row), Current(row)))
			statements.push_back(std::move(*update));
	}
	for (size_t i = 0; i < fAdded.size(); i++) {
		statements.push_back(
			EditStatements::Insert(fPlan, Columns(), Current(fResult->RowCount() + static_cast<int>(i))));
	}
	return statements;
}


EditStatements::RowValues
ResultEdits::Original(int row) const
{
	EditStatements::RowValues values;
	for (int column = 0; column < fResult->ColumnCount(); column++)
		values.push_back(fResult->Cell(row, column));
	return values;
}


EditStatements::RowValues
ResultEdits::Current(int row) const
{
	EditStatements::RowValues values;
	for (int column = 0; column < fResult->ColumnCount(); column++)
		values.push_back(Cell(row, column));
	return values;
}

} // namespace spyhop
