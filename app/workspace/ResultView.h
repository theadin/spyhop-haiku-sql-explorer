#pragma once

#include <GroupView.h>

#include <memory>
#include <optional>
#include <string>

#include "core/model/ResultSet.h"
#include "core/model/StatementResult.h"

class BStringView;

namespace spyhop {

class ResultGrid;

// The content of a result tab: the grid, and a line below it about the rows and the selection
class ResultView : public BGroupView {
public:
	ResultView(const std::shared_ptr<ResultSet>& result, const std::string& sql);

	// Shows the rows that arrived since the last call
	void Update();

	// The statement has ended, with success, an error or Stop
	void Finish(const StatementResult& result);

	ResultGrid* Grid() const { return fGrid; }
	const std::string& Sql() const { return fSql; }

	// A kept result stays when the next script runs
	bool isKept = false;

	// The line below the grid
	const std::string& Summary() const { return fSummary; }

private:
	void UpdateSummary();

	const std::shared_ptr<ResultSet> fResult;
	const std::string fSql;
	bool fIsFinished = false;
	std::string fTimes;
	std::string fSummary;
	ResultGrid* fGrid;
	BStringView* fSummaryView;
};

} // namespace spyhop
