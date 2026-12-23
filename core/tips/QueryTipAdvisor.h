#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/model/Metadata.h"
#include "core/tips/ExplainPlan.h"

namespace spyhop {

// One piece of advice about a statement
struct QueryTip {
	// What it is about. The tests and the window rely on this, not on the text.
	enum class Rule {
		// From the text and the indexes of the tables
		MissingIndex,
		FunctionOnColumn,
		LeadingWildcard,
		ImplicitConversion,
		OrAcrossColumns,
		SelectStar,
		LargeOffset,
		OffsetWithoutOrder,
		NotInSubquery,
		NullComparison,
		OrderByRand,
		UnionAllHint,
		ChangeWithoutWhere,
		SmallTable,

		// From the server's plan
		FullScan,
		IndexNotChosen,
		Filesort,
		TemporaryTable,
		JoinBuffer,
		ImpossibleWhere,
		DependentSubquery,
		FullIndexScan,

		// About the analysis itself
		Unsupported,
		ExplainFailed,
		MetadataFailed,
		NotAnalysed
	};

	enum class Severity {
		Info,			// good to know
		Suggestion,		// the statement could probably be faster
		Warning			// it is likely slow, or a mistake
	};

	Rule rule;
	Severity severity;
	std::string title;
	std::string detail;
	// A statement that would help, such as CREATE INDEX
	std::optional<std::string> suggestedSql = std::nullopt;
};


// Looks for ways to make a SELECT, UPDATE or DELETE faster. It compares the columns in the text with the indexes of the
// tables, and adds what the server's EXPLAIN says. It changes nothing.
namespace QueryTipAdvisor {

// Why a statement gets no tips, or empty when it can get some
std::optional<std::string> CheckSupported(std::string_view statement);

// The columns and indexes of a table, or empty when it does not exist. May throw.
using TableReader = std::function<std::optional<TableTuningInfo>(const std::string& schema, const std::string& table)>;

// Runs an EXPLAIN statement. May throw.
using Explainer = std::function<ExplainPlan(const std::string& sql)>;

// The most important tips come first. What cannot be looked up is said in a tip, so this never throws. Nothing is sent to
// the server for a statement that is not supported.
std::vector<QueryTip> Analyze(std::string_view statement, const std::optional<std::string>& defaultSchema,
	const TableReader& readTable, const Explainer& explain);

} // namespace QueryTipAdvisor

} // namespace spyhop
