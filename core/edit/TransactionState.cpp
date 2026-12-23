#include "core/edit/TransactionState.h"

#include "core/sql/TransactionStatement.h"
#include "core/text/Ascii.h"
#include "core/text/NumberText.h"
#include "core/text/Utf8.h"

namespace spyhop {

namespace {

// "Deadlock found when trying to get lock", on both servers
constexpr unsigned int kDeadlock = 1213;

} // namespace


void
TransactionState::SetAutoCommit(bool isAutoCommit)
{
	if (isAutoCommit && !fIsAutoCommit)
		Clear();
	fIsAutoCommit = isAutoCommit;
}


TransactionState::Note
TransactionState::StatementSucceeded(const std::string& sql, int64_t rowsAffected)
{
	using TransactionStatement::Effect;
	const Note noteOfCommit = HasPending() ? Note::ImplicitlyCommitted : Note::None;
	switch (TransactionStatement::Classify(sql)) {
		case Effect::Begin:
			Clear();
			fIsExplicit = true;
			return noteOfCommit;

		case Effect::Commit:
		case Effect::Rollback: {
			const bool isChained = fIsExplicit && TransactionStatement::ChainsNewTransaction(sql);
			Clear();
			fIsExplicit = isChained;
			return Note::None;
		}

		case Effect::ImplicitCommit:
			Clear();
			return noteOfCommit;

		case Effect::SetsAutocommit:
			// The caller asks the server for the mode, and calls SetAutoCommit
		case Effect::Savepoint:
			return Note::None;

		case Effect::Other:
			break;
	}
	if (IsActive() && TransactionStatement::MayChangeData(sql))
		AddPending(sql, rowsAffected, false);
	return Note::None;
}


TransactionState::Note
TransactionState::StatementFailed(unsigned int errorNumber)
{
	if (errorNumber != kDeadlock || (!HasPending() && !fIsExplicit))
		return Note::None;
	Clear();
	return Note::RolledBackByDeadlock;
}


void
TransactionState::EditsApplied(const std::vector<StatementResult>& statements)
{
	if (!IsActive())
		return;
	for (const StatementResult& statement : statements)
		AddPending(statement.sql, statement.rowsAffected, true);
}


bool
TransactionState::SessionLost()
{
	const bool hasLostSomething = HasPending() || fIsExplicit;
	Clear();
	return hasLostSomething;
}


void
TransactionState::AddPending(const std::string& sql, int64_t rowsAffected, bool isGridEdit)
{
	fPendingCount++;
	if (fPending.size() >= kMaxKeptStatements)
		return;

	const std::string_view text = Ascii::Trim(sql);
	std::string kept(Utf8::FirstCharacters(text, kMaxKeptLength));
	if (kept.size() < text.size())
		kept += "…";
	fPending.push_back({ std::move(kept), rowsAffected, std::chrono::system_clock::now(), isGridEdit });
}


void
TransactionState::Clear()
{
	fPendingCount = 0;
	fPending.clear();
	fIsExplicit = false;
}


std::string
FormatPending(const TransactionState& state,
	const std::function<std::string(std::chrono::system_clock::time_point)>& timeText)
{
	std::string text;
	for (size_t i = 0; i < state.Pending().size(); i++) {
		// "-- 3.  14:02:17  grid edit  (2 rows affected)"
		const PendingStatement& statement = state.Pending()[i];
		text += (i > 0 ? "\n" : "") + std::string("-- ") + std::to_string(i + 1) + ".  " + timeText(statement.time);
		if (statement.isGridEdit)
			text += "  grid edit";
		if (statement.rowsAffected >= 0) {
			text += "  (" + NumberText::WithThousands(statement.rowsAffected)
				+ (statement.rowsAffected == 1 ? " row affected)" : " rows affected)");
		}
		text += "\n" + statement.sql + (statement.sql.ends_with(';') ? "\n" : ";\n");
	}

	// Those whose text was not kept
	if (const size_t hiddenCount = state.PendingCount() - state.Pending().size(); hiddenCount > 0)
		text += "\n-- … and " + NumberText::WithThousands(hiddenCount) + " more statement(s) (not shown)\n";
	return text;
}

} // namespace spyhop
