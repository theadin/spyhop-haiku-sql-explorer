#include "core/sql/SelectAnalyzer.h"

#include <algorithm>
#include <array>
#include <set>

#include "core/sql/SqlStatementSplitter.h"
#include "core/sql/SqlTokenizer.h"

namespace spyhop::SelectAnalyzer {

namespace {

// Words that can stand between SELECT and its list
constexpr std::array<std::string_view, 9> kModifiers = { "ALL", "HIGH_PRIORITY", "STRAIGHT_JOIN", "SQL_SMALL_RESULT",
	"SQL_BIG_RESULT", "SQL_BUFFER_RESULT", "SQL_NO_CACHE", "SQL_CACHE", "SQL_CALC_FOUND_ROWS" };

// A call to one of these outside a subquery makes aggregated rows
constexpr std::array<std::string_view, 18> kAggregateFunctions = { "COUNT", "SUM", "AVG", "MIN", "MAX", "GROUP_CONCAT",
	"JSON_ARRAYAGG", "JSON_OBJECTAGG", "BIT_AND", "BIT_OR", "BIT_XOR", "STD", "STDDEV", "STDDEV_POP", "STDDEV_SAMP",
	"VAR_POP", "VAR_SAMP", "VARIANCE" };

// What a row can be other than a row of the table. When a query has several of these, the first one is reported.
enum class Feature {
	Join,
	GroupBy,
	Having,
	Distinct,
	Union,
	Aggregate,
	Window,
	VersionComment
};


std::string
ReasonFor(Feature feature)
{
	switch (feature) {
		case Feature::Join:
			return "the query joins several tables";
		case Feature::GroupBy:
			return "the query uses GROUP BY";
		case Feature::Having:
			return "the query uses HAVING";
		case Feature::Distinct:
			return "the query uses DISTINCT";
		case Feature::Union:
			return "the query combines several SELECTs";
		case Feature::Aggregate:
			return "the query uses aggregate functions";
		case Feature::Window:
			return "the query uses window functions";
		case Feature::VersionComment:
			return "the query contains a version-specific comment (/*! … */)";
	}
	return {};
}


SelectAnalysis
ReadOnly(const std::string& reason)
{
	SelectAnalysis analysis;
	analysis.readOnlyReason = reason;
	return analysis;
}


template<size_t Count>
bool
IsOneOf(const SqlToken& token, const std::array<std::string_view, Count>& words)
{
	return std::any_of(words.begin(), words.end(), [&](std::string_view word) { return token.IsWord(word); });
}


// The feature that a word outside of all subqueries stands for
std::optional<Feature>
FeatureOf(const SqlToken& token, bool isCall)
{
	if (token.kind == SqlToken::Kind::ExecutableComment)
		return Feature::VersionComment;

	// Quoted names are no keywords: a column can be called `group`
	if (token.kind != SqlToken::Kind::Word)
		return std::nullopt;
	if (isCall && IsOneOf(token, kAggregateFunctions))
		return Feature::Aggregate;
	if (token.IsWord("JOIN") || token.IsWord("STRAIGHT_JOIN"))
		return Feature::Join;
	if (token.IsWord("GROUP"))
		return Feature::GroupBy;
	if (token.IsWord("HAVING"))
		return Feature::Having;
	if (token.IsWord("DISTINCT") || token.IsWord("DISTINCTROW"))
		return Feature::Distinct;
	if (token.IsWord("UNION") || token.IsWord("INTERSECT") || token.IsWord("EXCEPT"))
		return Feature::Union;
	if (token.IsWord("OVER") || token.IsWord("WINDOW"))
		return Feature::Window;
	return std::nullopt;
}


// Looks through the statement, but not into "(SELECT ...)": what a subquery does does not change the rows of the outer one
std::optional<Feature>
FindUnsupportedFeature(const std::vector<SqlToken>& tokens)
{
	std::set<Feature> found;

	// One entry for each open parenthesis; true when it opens a subquery
	std::vector<bool> parentheses;
	int subqueryDepth = 0;
	for (size_t i = 0; i < tokens.size(); i++) {
		if (tokens[i].IsSymbol('(')) {
			const bool opensSubquery
				= i + 1 < tokens.size() && (tokens[i + 1].IsWord("SELECT") || tokens[i + 1].IsWord("WITH"));
			parentheses.push_back(opensSubquery);
			subqueryDepth += opensSubquery ? 1 : 0;
			continue;
		}
		if (tokens[i].IsSymbol(')')) {
			if (!parentheses.empty()) {
				subqueryDepth -= parentheses.back() ? 1 : 0;
				parentheses.pop_back();
			}
			continue;
		}
		if (subqueryDepth > 0)
			continue;
		if (const auto feature = FeatureOf(tokens[i], i + 1 < tokens.size() && tokens[i + 1].IsSymbol('(')))
			found.insert(*feature);
	}
	return found.empty() ? std::nullopt : std::optional(*found.begin());
}


// True when the first tokens are names with points between them: "t" or "schema.t"
bool
IsNamePath(const std::vector<SqlToken>& tokens, size_t length)
{
	if (length % 2 == 0 || length > 5)
		return false;
	for (size_t i = 0; i < length; i++) {
		if (i % 2 == 0 ? !tokens[i].IsName() : !tokens[i].IsSymbol('.'))
			return false;
	}
	return true;
}


SelectItem
ClassifyItem(const std::vector<SqlToken>& item)
{
	// "*", "t.*" and "schema.t.*"
	const size_t count = item.size();
	if (count == 1 && item[0].IsSymbol('*'))
		return { SelectItem::Kind::Star, "" };
	if (count >= 3 && item[count - 1].IsSymbol('*') && item[count - 2].IsSymbol('.') && IsNamePath(item, count - 2))
		return { SelectItem::Kind::Star, "" };

	// A column is a name, perhaps with others in front of it
	if (count == 0 || !item[0].IsName())
		return {};
	size_t pathLength = 1;
	while (pathLength + 1 < count && pathLength < 5 && item[pathLength].IsSymbol('.') && item[pathLength + 1].IsName())
		pathLength += 2;
	const SelectItem column = { SelectItem::Kind::Column, item[pathLength - 1].value };

	// Behind it there is nothing, "AS alias" or an alias. Everything else makes it an expression. The words of operators are
	// reserved, so they are not taken for an alias.
	const size_t remaining = count - pathLength;
	if (remaining == 0)
		return column;
	const SqlToken& last = item[count - 1];
	if (remaining == 2 && item[pathLength].IsWord("AS") && (last.kind == SqlToken::Kind::Word
			|| last.kind == SqlToken::Kind::QuotedName || last.kind == SqlToken::Kind::Text))
		return column;
	if (remaining == 1 && (last.IsName() || last.kind == SqlToken::Kind::Text))
		return column;
	return {};
}


// Reads the list up to the FROM of the statement, and leaves the position there
std::vector<SelectItem>
ReadSelectList(const std::vector<SqlToken>& tokens, size_t& position)
{
	std::vector<SelectItem> items;
	std::vector<SqlToken> current;
	int depth = 0;
	for (; position < tokens.size(); position++) {
		// A FROM in parentheses belongs to a function such as EXTRACT(YEAR FROM d), or to a subquery
		const SqlToken& token = tokens[position];
		if (depth == 0 && token.IsWord("FROM"))
			break;
		if (token.IsSymbol('('))
			depth++;
		else if (token.IsSymbol(')'))
			depth--;
		if (depth == 0 && token.IsSymbol(',')) {
			items.push_back(ClassifyItem(current));
			current.clear();
			continue;
		}
		current.push_back(token);
	}
	items.push_back(ClassifyItem(current));
	return items;
}


// Reads "[schema.]table [[AS] alias]" and makes sure that no second table follows
SelectAnalysis
ReadTable(const std::vector<SqlToken>& tokens, size_t position, std::vector<SelectItem> items)
{
	if (position < tokens.size() && tokens[position].IsSymbol('('))
		return ReadOnly("the query reads from a subquery");
	if (position >= tokens.size() || !tokens[position].IsName())
		return ReadOnly("the query does not read from one plain table");

	SelectAnalysis analysis;
	analysis.items = std::move(items);
	analysis.table = tokens[position++].value;
	if (position + 1 < tokens.size() && tokens[position].IsSymbol('.') && tokens[position + 1].IsName()) {
		analysis.schema = analysis.table;
		analysis.table = tokens[position + 1].value;
		position += 2;
	}

	// "FROM a x, b" is a join too
	if (position < tokens.size() && tokens[position].IsWord("AS"))
		position += 2;
	else if (position < tokens.size() && tokens[position].IsName())
		position++;
	if (position < tokens.size() && tokens[position].IsSymbol(','))
		return ReadOnly(ReasonFor(Feature::Join));
	return analysis;
}

} // namespace


SelectAnalysis
Analyze(std::string_view sql)
{
	const std::vector<SqlStatement> statements = SqlStatementSplitter::Split(sql);
	if (statements.size() != 1)
		return ReadOnly("only a single SELECT statement can be edited");

	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(statements[0].text);
	if (tokens.empty() || !tokens[0].IsWord("SELECT")) {
		return ReadOnly(!tokens.empty() && tokens[0].IsWord("WITH") ? "the query uses a WITH clause"
			: "only the result of a plain SELECT can be edited");
	}
	if (const std::optional<Feature> feature = FindUnsupportedFeature(tokens))
		return ReadOnly(ReasonFor(*feature));

	size_t position = 1;
	while (position < tokens.size() && tokens[position].kind == SqlToken::Kind::Word && IsOneOf(tokens[position], kModifiers))
		position++;
	std::vector<SelectItem> items = ReadSelectList(tokens, position);
	if (position >= tokens.size())
		return ReadOnly("the query has no FROM clause");
	return ReadTable(tokens, position + 1, std::move(items));
}

} // namespace spyhop::SelectAnalyzer
