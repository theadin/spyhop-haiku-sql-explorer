#include "core/tips/QueryShape.h"

#include <algorithm>
#include <charconv>
#include <functional>
#include <initializer_list>

#include "core/sql/SqlTokenizer.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

using Operator = ColumnPredicate::Operator;
using Operand = ColumnPredicate::Operand;
using Kind = SqlToken::Kind;


bool
IsAnyWord(const SqlToken& token, std::initializer_list<std::string_view> words)
{
	return token.kind == Kind::Word
		&& std::any_of(words.begin(), words.end(), [&](std::string_view word) { return token.IsWord(word); });
}


bool
IsSameColumn(const ColumnRef& left, const ColumnRef& right)
{
	return left.qualifier.has_value() == right.qualifier.has_value()
		&& Ascii::EqualsIgnoreCase(left.qualifier.value_or(""), right.qualifier.value_or(""))
		&& Ascii::EqualsIgnoreCase(left.column, right.column);
}


void
AddDistinct(std::vector<ColumnRef>& columns, const ColumnRef& column)
{
	if (std::none_of(columns.begin(), columns.end(), [&](const ColumnRef& known) { return IsSameColumn(known, column); }))
		columns.push_back(column);
}


bool
StartsWithWildcard(std::string_view pattern)
{
	return pattern.starts_with('%') || pattern.starts_with('_');
}


// Walks through the tokens of one statement and collects what it finds. Positions are token numbers, and an end is the
// position behind the last token.
class Parser {
public:
	explicit Parser(std::vector<SqlToken> tokens);

	QueryShape Parse(QueryShape::Kind kind);

private:
	struct Range {
		int start;
		int end;
	};

	enum class RawOperator {
		Equal,
		NullSafeEqual,
		NotEqual,
		Range,
		In,
		Like,
		Between,
		Is,
		Regexp
	};

	// An operator in the text. NOT IN and NOT LIKE are one operator of two tokens.
	struct OperatorMatch {
		int index;
		int length;
		RawOperator kind;
		bool isNegated = false;
	};

	// One side of a comparison. The kind is Column when it mentions columns.
	struct Side {
		Operand kind = Operand::None;
		std::vector<ColumnRef> columns = {};
		// Just a column and nothing else
		bool isPlainColumn = false;

		// What a side stands for when it is the value of a comparison
		Operand AsValue() const { return kind == Operand::Column ? Operand::Constant : kind; }
	};

	// Where a comparison is
	struct Place {
		bool isInOrGroup;
		bool isFromJoin;
	};

	void ParseSelect();
	void ParseUpdate();
	void ParseDelete();

	void ParseClauses(int start, int end);
	bool IsClauseStart(int index) const;
	int NextClause(int start, int end) const;
	bool HasStar(int start, int end) const;
	void ParseOrderBy(int start, int end);
	void ParseLimit(int start, int end);

	void ParseTables(int start, int end);
	void AddUsing(int start, int end, const std::optional<TableReference>& previous,
		const std::optional<TableReference>& joined);
	int SkipAlias(int index, int end) const;
	int SkipIndexHints(int index, int end);
	bool IsJoinWord(int index) const;

	void ParseCondition(int start, int end, Place place);
	void ParseComparison(int start, int end, Place place);
	void ParseIn(const Side& left, int start, int end, bool isNegated, Place place);
	Operator LikeOperator(int start, int end) const;
	std::optional<OperatorMatch> FindOperator(int start, int end) const;
	std::optional<RawOperator> WordOperator(int index) const;
	std::vector<Range> SplitAnd(int start, int end) const;
	int OrLength(int index) const;

	void AddComparison(const Side& left, const Side& right, Operator comparison, Place place);
	void AddSingle(const Side& left, Operator comparison, Operand compared, Place place);

	Side ReadSide(int start, int end) const;
	Operand ReadValue(int start, int end) const;
	std::optional<ColumnRef> ReadColumn(int start, int end) const;
	std::optional<std::vector<ColumnRef>> FindColumns(int start, int end) const;
	int SkipInterval(int index, int end, std::vector<ColumnRef>& columns) const;

	// ---- Tokens ----

	bool IsSymbol(int index, int end, char symbol) const { return index < end && fTokens[index].IsSymbol(symbol); }
	bool IsWord(int index, int end, std::string_view word) const { return index < end && fTokens[index].IsWord(word); }
	bool IsKind(int index, int end, Kind kind) const { return index < end && fTokens[index].kind == kind; }
	bool IsNameAfterDot(int index) const
	{
		return fTokens[index].kind == Kind::Word || fTokens[index].kind == Kind::QuotedName;
	}
	int MatchingClose(int open) const;

	// The first token at the level of the start for which the function is true, or -1
	int FindTop(int start, int end, const std::function<bool(int)>& isMatch) const;

	// Cuts at separators at the level of the start. The function gives how many tokens the separator at an index has.
	std::vector<Range> SplitTop(int start, int end, const std::function<int(int)>& separatorLength) const;
	std::vector<Range> SplitAtCommas(int start, int end) const;

	const std::vector<SqlToken> fTokens;
	const int fCount;

	// How deep each token is in parentheses and CASE ... END. The tokens that open and close a level are outside it.
	std::vector<int> fDepth;

	QueryShape fShape;
};


Parser::Parser(std::vector<SqlToken> tokens)
	:
	fTokens(std::move(tokens)),
	fCount(static_cast<int>(fTokens.size())),
	fDepth(fTokens.size())
{
	int level = 0;
	int openCaseCount = 0;
	for (int i = 0; i < fCount; i++) {
		const bool closesCase = fTokens[i].IsWord("END") && openCaseCount > 0;
		if (closesCase)
			openCaseCount--;
		if (closesCase || fTokens[i].IsSymbol(')'))
			level = std::max(0, level - 1);
		fDepth[i] = level;
		if (fTokens[i].IsWord("CASE"))
			openCaseCount++;
		if (fTokens[i].IsWord("CASE") || fTokens[i].IsSymbol('('))
			level++;
	}
}


QueryShape
Parser::Parse(QueryShape::Kind kind)
{
	fShape.kind = kind;
	for (int i = 0; i + 1 < fCount; i++)
		fShape.hasSubquery = fShape.hasSubquery || (fTokens[i].IsSymbol('(') && fTokens[i + 1].IsWord("SELECT"));

	// With UNION, ORDER BY and LIMIT belong to the whole result, so nothing more is read
	if (FindTop(0, fCount, [&](int i) { return IsAnyWord(fTokens[i], { "UNION", "INTERSECT", "EXCEPT" }); }) >= 0) {
		fShape.hasUnion = true;
		fShape.isUnionDistinct
			= FindTop(0, fCount, [&](int i) { return IsWord(i, fCount, "UNION") && !IsWord(i + 1, fCount, "ALL"); }) >= 0;
		fShape.isPartial = true;
		return fShape;
	}

	switch (kind) {
		case QueryShape::Kind::Select:
			ParseSelect();
			break;
		case QueryShape::Kind::Update:
			ParseUpdate();
			break;
		case QueryShape::Kind::Delete:
			ParseDelete();
			break;
	}
	return fShape;
}


// #pragma mark - Statements


// SELECT [modifiers] list [FROM tables] [WHERE ...] [GROUP BY ...] [ORDER BY ...] [LIMIT ...]
void
Parser::ParseSelect()
{
	int listStart = 1;
	while (listStart < fCount && IsAnyWord(fTokens[listStart], { "DISTINCT", "DISTINCTROW", "ALL", "HIGH_PRIORITY",
			"STRAIGHT_JOIN", "SQL_SMALL_RESULT", "SQL_BIG_RESULT", "SQL_BUFFER_RESULT", "SQL_NO_CACHE", "SQL_CACHE",
			"SQL_CALC_FOUND_ROWS" })) {
		listStart++;
	}

	// Without a FROM the list goes to the first clause: SELECT 1 LIMIT 1
	const int from = FindTop(1, fCount, [&](int i) { return IsWord(i, fCount, "FROM"); });
	const int listEnd = from >= 0 ? from : NextClause(1, fCount);
	fShape.selectsStar = HasStar(listStart, listEnd);
	if (from < 0) {
		ParseClauses(listEnd, fCount);
		return;
	}
	const int tablesEnd = NextClause(from + 1, fCount);
	ParseTables(from + 1, tablesEnd);
	ParseClauses(tablesEnd, fCount);
}


// UPDATE [LOW_PRIORITY] [IGNORE] tables SET assignments [WHERE ...] [ORDER BY ...] [LIMIT ...]
void
Parser::ParseUpdate()
{
	int start = 1;
	while (start < fCount && IsAnyWord(fTokens[start], { "LOW_PRIORITY", "IGNORE" }))
		start++;
	const int set = FindTop(start, fCount, [&](int i) { return IsWord(i, fCount, "SET"); });
	if (set < 0) {
		fShape.isPartial = true;
		return;
	}
	ParseTables(start, set);
	ParseClauses(set + 1, fCount);
}


// DELETE [modifiers] FROM table, DELETE t1 FROM t1 JOIN t2, or DELETE FROM t1 USING t1 JOIN t2
void
Parser::ParseDelete()
{
	const int from = FindTop(1, fCount, [&](int i) { return IsWord(i, fCount, "FROM"); });
	if (from < 0) {
		fShape.isPartial = true;
		return;
	}

	// In the last form the real list of tables is behind USING
	const int end = NextClause(from + 1, fCount);
	const int usingIndex
		= FindTop(from + 1, end, [&](int i) { return IsWord(i, end, "USING") && !IsSymbol(i + 1, fCount, '('); });
	ParseTables((usingIndex >= 0 ? usingIndex : from) + 1, end);
	ParseClauses(end, fCount);
}


// #pragma mark - Clauses


void
Parser::ParseClauses(int start, int end)
{
	while (true) {
		start = NextClause(start, end);
		if (start >= end)
			return;
		const SqlToken& word = fTokens[start];
		const int bodyStart = start + 1;
		const int bodyEnd = NextClause(bodyStart, end);
		if (word.IsWord("WHERE")) {
			fShape.hasWhere = true;
			fShape.hasTopLevelOr = FindTop(bodyStart, bodyEnd, [&](int i) { return OrLength(i) > 0; }) >= 0;
			ParseCondition(bodyStart, bodyEnd, { false, false });
		} else if (word.IsWord("GROUP")) {
			fShape.hasGroupBy = true;
		} else if (word.IsWord("ORDER")) {
			fShape.hasOrderBy = true;
			ParseOrderBy(IsWord(bodyStart, bodyEnd, "BY") ? bodyStart + 1 : bodyStart, bodyEnd);
		} else if (word.IsWord("LIMIT")) {
			fShape.hasLimit = true;
			ParseLimit(bodyStart, bodyEnd);
		}
		start = bodyEnd;
	}
}


bool
Parser::IsClauseStart(int index) const
{
	const SqlToken& token = fTokens[index];

	// "USE INDEX FOR ORDER BY (name)" belongs to a table
	if (IsAnyWord(token, { "GROUP", "ORDER" }))
		return index == 0 || !fTokens[index - 1].IsWord("FOR");

	// Only FOR UPDATE and FOR SHARE are a clause
	if (token.IsWord("FOR"))
		return IsWord(index + 1, fCount, "UPDATE") || IsWord(index + 1, fCount, "SHARE");
	return IsAnyWord(token, { "WHERE", "HAVING", "WINDOW", "LIMIT", "LOCK", "INTO", "PROCEDURE" });
}


int
Parser::NextClause(int start, int end) const
{
	for (int i = start; i < end; i++) {
		if (fDepth[i] == 0 && IsClauseStart(i))
			return i;
	}
	return end;
}


// Is one of the items "*" or "table.*"?
bool
Parser::HasStar(int start, int end) const
{
	for (const Range& item : SplitAtCommas(start, end)) {
		const int length = item.end - item.start;
		if (length >= 1 && fTokens[item.end - 1].IsSymbol('*')
			&& (length == 1 || (length >= 3 && fTokens[item.end - 2].IsSymbol('.')))) {
			return true;
		}
	}
	return false;
}


void
Parser::ParseOrderBy(int start, int end)
{
	for (const Range& item : SplitAtCommas(start, end)) {
		if (item.start == item.end)
			continue;
		const SqlToken& last = fTokens[item.end - 1];
		const bool isDescending = last.IsWord("DESC");
		const int itemEnd = isDescending || last.IsWord("ASC") ? item.end - 1 : item.end;
		if (const std::optional<ColumnRef> column = ReadColumn(item.start, itemEnd)) {
			fShape.orderBy.push_back({ *column, isDescending });
			continue;
		}
		for (int i = item.start; i + 1 < itemEnd; i++) {
			if (fTokens[i].IsWord("RAND") && fTokens[i + 1].IsSymbol('('))
				fShape.isOrderedByRand = true;
		}
	}
}


// LIMIT count, LIMIT offset, count, or LIMIT count OFFSET offset
void
Parser::ParseLimit(int start, int end)
{
	int offset = -1;
	if (IsSymbol(start + 1, end, ','))
		offset = start;
	for (int i = start + 1; i + 1 < end && offset < 0; i++) {
		if (fTokens[i].IsWord("OFFSET"))
			offset = i + 1;
	}
	if (offset < 0 || fTokens[offset].kind != Kind::Number)
		return;

	const std::string& text = fTokens[offset].value;
	int64_t number = 0;
	const auto result = std::from_chars(text.data(), text.data() + text.size(), number);
	if (result.ec == std::errc() && result.ptr == text.data() + text.size())
		fShape.offset = number;
}


// #pragma mark - Tables


// Tables with commas or JOIN words between them, each JOIN with its ON or USING
void
Parser::ParseTables(int start, int end)
{
	// Without what follows, which must not be taken for an alias
	const std::vector<SqlToken> tokens(fTokens.begin(), fTokens.begin() + end);
	std::optional<TableReference> previous;
	int i = start;
	while (i < end) {
		std::optional<TableReference> table;
		if (fTokens[i].IsSymbol('(') || (fTokens[i].IsName() && IsSymbol(i + 1, end, '('))) {
			// "(SELECT ...) x" and "JSON_TABLE(...) x" are skipped, so the rest of the list can be read
			fShape.isPartial = true;
			const int close = MatchingClose(fTokens[i].IsSymbol('(') ? i : i + 1);
			if (close < 0)
				return;
			i = SkipAlias(close + 1, end);
		} else {
			size_t position = static_cast<size_t>(i);
			table = JoinContextParser::ReadTableReference(tokens, position);
			if (!table) {
				fShape.isPartial = true;
				return;
			}
			fShape.tables.push_back(*table);
			i = static_cast<int>(position);
			if (IsWord(i, end, "PARTITION")) {
				fShape.isPartial = true;
				return;
			}
			i = SkipIndexHints(i, end);
		}

		// The condition goes on to a comma or the next JOIN word
		if (IsWord(i, end, "ON")) {
			int conditionEnd
				= FindTop(i + 1, end, [&](int index) { return fTokens[index].IsSymbol(',') || IsJoinWord(index); });
			if (conditionEnd < 0)
				conditionEnd = end;
			ParseCondition(i + 1, conditionEnd, { false, true });
			i = conditionEnd;
		} else if (IsWord(i, end, "USING") && IsSymbol(i + 1, end, '(')) {
			const int close = MatchingClose(i + 1);
			if (close < 0) {
				fShape.isPartial = true;
				return;
			}
			AddUsing(i + 2, close, previous, table);
			i = close + 1;
		}
		if (table)
			previous = table;

		// Then the list ends, or a comma or the words of the next join follow
		if (i >= end)
			return;
		if (fTokens[i].IsSymbol(',')) {
			i++;
			continue;
		}
		bool hasJoin = false;
		while (i < end && !hasJoin && (IsJoinWord(i) || fTokens[i].IsWord("OUTER"))) {
			hasJoin = IsAnyWord(fTokens[i], { "JOIN", "STRAIGHT_JOIN" });
			i++;
		}
		if (!hasJoin) {
			fShape.isPartial = true;
			return;
		}
	}
}


// "a JOIN b USING (id)" compares the column in both tables
void
Parser::AddUsing(int start, int end, const std::optional<TableReference>& previous,
	const std::optional<TableReference>& joined)
{
	if (!previous || !joined)
		return;
	for (int i = start; i < end; i++) {
		if (!fTokens[i].IsName())
			continue;
		const ColumnRef earlier{ previous->Qualifier(), fTokens[i].value };
		const ColumnRef later{ joined->Qualifier(), fTokens[i].value };
		fShape.predicates.push_back({ later, Operator::Equal, false, Operand::Column, earlier, false, true });
		fShape.predicates.push_back({ earlier, Operator::Equal, false, Operand::Column, later, false, true });
	}
}


int
Parser::SkipAlias(int index, int end) const
{
	if (index + 1 < end && fTokens[index].IsWord("AS"))
		return index + 2;
	return index < end && fTokens[index].IsName() ? index + 1 : index;
}


// "USE INDEX (...)", "FORCE INDEX FOR ORDER BY (...)" and "IGNORE KEY (...)" behind a table
int
Parser::SkipIndexHints(int index, int end)
{
	while (index + 1 < end && IsAnyWord(fTokens[index], { "USE", "FORCE", "IGNORE" })
		&& IsAnyWord(fTokens[index + 1], { "INDEX", "KEY" })) {
		fShape.hasIndexHint = true;
		index += 2;
		while (index < end && !fTokens[index].IsSymbol('('))
			index++;
		const int close = index < end ? MatchingClose(index) : -1;
		if (close < 0) {
			fShape.isPartial = true;
			return end;
		}
		index = close + 1;
	}
	return index;
}


// LEFT( and RIGHT( are functions
bool
Parser::IsJoinWord(int index) const
{
	if (IsAnyWord(fTokens[index], { "LEFT", "RIGHT" }))
		return !IsSymbol(index + 1, fCount, '(');
	return IsAnyWord(fTokens[index], { "JOIN", "INNER", "CROSS", "NATURAL", "STRAIGHT_JOIN" });
}


// #pragma mark - Conditions


void
Parser::ParseCondition(int start, int end, Place place)
{
	if (start >= end)
		return;

	// "( ... )" around everything. A subquery in parentheses is no condition.
	if (fTokens[start].IsSymbol('(') && MatchingClose(start) == end - 1) {
		if (!IsWord(start + 1, end, "SELECT"))
			ParseCondition(start + 1, end - 1, place);
		return;
	}

	// "NOT ( ... )": the parts do not say which rows stay
	if (fTokens[start].IsWord("NOT") && IsSymbol(start + 1, end, '(') && MatchingClose(start + 1) == end - 1) {
		ParseCondition(start + 2, end - 1, { true, place.isFromJoin });
		return;
	}

	// OR binds weaker than AND, so it is looked for first
	const std::vector<Range> orParts = SplitTop(start, end, [&](int i) { return OrLength(i); });
	if (orParts.size() > 1) {
		const size_t firstNew = fShape.predicates.size();
		for (const Range& part : orParts)
			ParseCondition(part.start, part.end, { true, place.isFromJoin });
		std::vector<ColumnRef> columns;
		for (size_t i = firstNew; i < fShape.predicates.size(); i++)
			AddDistinct(columns, fShape.predicates[i].column);
		fShape.orGroups.push_back(std::move(columns));
		return;
	}

	const std::vector<Range> andParts = SplitAnd(start, end);
	if (andParts.size() > 1) {
		for (const Range& part : andParts)
			ParseCondition(part.start, part.end, place);
		return;
	}
	ParseComparison(start, end, place);
}


// "operand operator operand". Anything else, such as EXISTS (...) or MATCH ... AGAINST, reports nothing.
void
Parser::ParseComparison(int start, int end, Place place)
{
	const bool isNegatedBefore = fTokens[start].IsWord("NOT");
	if (isNegatedBefore)
		start++;
	if (start >= end)
		return;
	const std::optional<OperatorMatch> found = FindOperator(start, end);
	if (!found || found->index <= start)
		return;
	const Side left = ReadSide(start, found->index);
	const int rightStart = found->index + found->length;
	const bool isNegated = isNegatedBefore || found->isNegated;

	switch (found->kind) {
		case RawOperator::Between: {
			// The lower value says what the column is compared to
			const int lowEnd = FindTop(rightStart, end, [&](int i) { return IsWord(i, end, "AND"); });
			AddSingle(left, isNegated ? Operator::Other : Operator::Range,
				ReadSide(rightStart, lowEnd < 0 ? end : lowEnd).AsValue(), place);
			break;
		}
		case RawOperator::In:
			ParseIn(left, rightStart, end, isNegated, place);
			break;
		case RawOperator::Like:
			AddSingle(left, isNegated ? Operator::Other : LikeOperator(rightStart, end), ReadSide(rightStart, end).AsValue(),
				place);
			break;
		case RawOperator::Regexp:
			AddSingle(left, Operator::Other, ReadSide(rightStart, end).AsValue(), place);
			break;
		case RawOperator::Is: {
			// IS NOT NULL and IS TRUE cannot be looked up in an index
			const bool isNull = rightStart + 1 == end && fTokens[rightStart].IsWord("NULL");
			AddSingle(left, isNull && !isNegated ? Operator::IsNull : Operator::Other, Operand::None, place);
			break;
		}
		default: {
			const Operator comparison = isNegated ? Operator::Other
				: found->kind == RawOperator::Equal ? Operator::Equal
				: found->kind == RawOperator::NullSafeEqual ? Operator::NullSafeEqual
				: found->kind == RawOperator::NotEqual ? Operator::NotEqual : Operator::Range;
			AddComparison(left, ReadSide(rightStart, end), comparison, place);
			break;
		}
	}
}


void
Parser::ParseIn(const Side& left, int start, int end, bool isNegated, Place place)
{
	Operand compared = Operand::Constant;
	if (IsSymbol(start, end, '(') && MatchingClose(start) == end - 1) {
		if (IsWord(start + 1, end - 1, "SELECT")) {
			// Also of interest when the left side is no column
			compared = Operand::Subquery;
			(isNegated ? fShape.hasNotInSubquery : fShape.hasInSubquery) = true;
		} else {
			// The first value stands for all of them
			const int firstEnd = FindTop(start + 1, end - 1, [&](int i) { return IsSymbol(i, end, ','); });
			compared = ReadSide(start + 1, firstEnd < 0 ? end - 1 : firstEnd).AsValue();
		}
	}
	AddSingle(left, isNegated ? Operator::NotInList : Operator::InList, compared, place);
}


Operator
Parser::LikeOperator(int start, int end) const
{
	if (IsKind(start, end, Kind::Text))
		return StartsWithWildcard(fTokens[start].value) ? Operator::LikeLeadingWildcard : Operator::LikePrefix;

	// CONCAT('%', ?): the first part decides
	if (IsWord(start, end, "CONCAT") && IsSymbol(start + 1, end, '(') && IsKind(start + 2, end, Kind::Text)
		&& StartsWithWildcard(fTokens[start + 2].value)) {
		return Operator::LikeLeadingWildcard;
	}
	return Operator::LikeUnknown;
}


// The comparison operator at the level of the start. The tokenizer gives each character of a symbol on its own.
std::optional<Parser::OperatorMatch>
Parser::FindOperator(int start, int end) const
{
	for (int i = start; i < end; i++) {
		if (fDepth[i] != fDepth[start])
			continue;
		const SqlToken& token = fTokens[i];
		if (token.kind == Kind::Word) {
			if (token.IsWord("NOT")) {
				if (const auto negated = i + 1 < end ? WordOperator(i + 1) : std::nullopt)
					return OperatorMatch{ i, 2, *negated, true };
			} else if (const auto word = WordOperator(i)) {
				return OperatorMatch{ i, 1, *word };
			}
			continue;
		}

		// "->" and "->>" read a part of a JSON value, "<<" and ">>" move bits
		if (token.IsSymbol('-') && IsSymbol(i + 1, end, '>')) {
			i += IsSymbol(i + 2, end, '>') ? 2 : 1;
			continue;
		}
		if ((token.IsSymbol('<') && IsSymbol(i + 1, end, '<')) || (token.IsSymbol('>') && IsSymbol(i + 1, end, '>'))) {
			i++;
			continue;
		}

		const bool isEqualNext = IsSymbol(i + 1, end, '=');
		if (token.IsSymbol('='))
			return OperatorMatch{ i, 1, RawOperator::Equal };
		if (token.IsSymbol('!') && isEqualNext)
			return OperatorMatch{ i, 2, RawOperator::NotEqual };
		if (token.IsSymbol('<') && isEqualNext && IsSymbol(i + 2, end, '>'))
			return OperatorMatch{ i, 3, RawOperator::NullSafeEqual };
		if (token.IsSymbol('<') && IsSymbol(i + 1, end, '>'))
			return OperatorMatch{ i, 2, RawOperator::NotEqual };
		if (token.IsSymbol('<') || token.IsSymbol('>'))
			return OperatorMatch{ i, isEqualNext ? 2 : 1, RawOperator::Range };
	}
	return std::nullopt;
}


std::optional<Parser::RawOperator>
Parser::WordOperator(int index) const
{
	const SqlToken& token = fTokens[index];
	if (token.IsWord("IN"))
		return RawOperator::In;
	if (token.IsWord("LIKE"))
		return RawOperator::Like;
	if (token.IsWord("BETWEEN"))
		return RawOperator::Between;
	if (token.IsWord("IS"))
		return RawOperator::Is;
	if (IsAnyWord(token, { "REGEXP", "RLIKE" }))
		return RawOperator::Regexp;
	return std::nullopt;
}


// How many tokens an OR, XOR or || has; 0 when there is none
int
Parser::OrLength(int index) const
{
	if (IsAnyWord(fTokens[index], { "OR", "XOR" }))
		return 1;
	return fTokens[index].IsSymbol('|') && IsSymbol(index + 1, fCount, '|') ? 2 : 0;
}


// Cuts at AND and &&, but not at the AND of BETWEEN
std::vector<Parser::Range>
Parser::SplitAnd(int start, int end) const
{
	std::vector<Range> parts;
	int partStart = start;
	int openBetweenCount = 0;
	for (int i = start; i < end; i++) {
		if (fDepth[i] != fDepth[start])
			continue;
		const bool isAnd = fTokens[i].IsWord("AND");
		if (fTokens[i].IsWord("BETWEEN")) {
			openBetweenCount++;
		} else if (isAnd && openBetweenCount > 0) {
			openBetweenCount--;
		} else if (isAnd || (fTokens[i].IsSymbol('&') && IsSymbol(i + 1, end, '&'))) {
			parts.push_back({ partStart, i });
			i += isAnd ? 0 : 1;
			partStart = i + 1;
		}
	}
	parts.push_back({ partStart, end });
	return parts;
}


void
Parser::AddComparison(const Side& left, const Side& right, Operator comparison, Place place)
{
	const bool isLeftColumn = left.kind == Operand::Column;
	const bool isRightColumn = right.kind == Operand::Column;
	if (!isLeftColumn || !isRightColumn) {
		// A column and a value, which may come first
		AddSingle(isLeftColumn ? left : right, comparison, (isLeftColumn ? right : left).kind, place);
		return;
	}

	// Two columns: both are reported. Only = and <=> can be looked up.
	if (left.columns.size() != 1 || right.columns.size() != 1)
		return;
	if (comparison != Operator::Equal && comparison != Operator::NullSafeEqual)
		comparison = Operator::Other;
	fShape.predicates.push_back({ left.columns[0], comparison, !left.isPlainColumn, Operand::Column, right.columns[0],
		place.isInOrGroup, place.isFromJoin });
	fShape.predicates.push_back({ right.columns[0], comparison, !right.isPlainColumn, Operand::Column, left.columns[0],
		place.isInOrGroup, place.isFromJoin });
}


// Only a side with exactly one column says something about that column
void
Parser::AddSingle(const Side& side, Operator comparison, Operand compared, Place place)
{
	if (side.kind == Operand::Column && side.columns.size() == 1) {
		fShape.predicates.push_back({ side.columns[0], comparison, !side.isPlainColumn, compared, std::nullopt,
			place.isInOrGroup, place.isFromJoin });
	}
}


// #pragma mark - Operands


Parser::Side
Parser::ReadSide(int start, int end) const
{
	// Parentheses around everything
	while (start < end && fTokens[start].IsSymbol('(') && MatchingClose(start) == end - 1) {
		if (IsWord(start + 1, end, "SELECT"))
			return { Operand::Subquery };
		start++;
		end--;
	}
	if (start >= end)
		return {};

	if (end - start == 1 && fTokens[start].kind == Kind::Word && fTokens[start].value.starts_with('$'))
		return { Operand::Placeholder };
	if (const std::optional<ColumnRef> column = ReadColumn(start, end))
		return { Operand::Column, { *column }, true };

	// An expression belongs to the columns it uses
	const std::optional<std::vector<ColumnRef>> columns = FindColumns(start, end);
	if (!columns)
		return { Operand::Subquery };
	if (!columns->empty())
		return { Operand::Column, *columns, false };
	return { ReadValue(start, end) };
}


Operand
Parser::ReadValue(int start, int end) const
{
	const int length = end - start;
	const SqlToken& first = fTokens[start];

	// 5, -5, 1.5, .5, 0x1F
	const int number = first.IsSymbol('-') || first.IsSymbol('+') ? start + 1 : start;
	if (IsKind(number, end, Kind::Number)) {
		const bool isDecimal
			= end - number == 3 && fTokens[number + 1].IsSymbol('.') && fTokens[number + 2].kind == Kind::Number;
		return end - number == 1 || isDecimal ? Operand::Number : Operand::Constant;
	}
	if (first.IsSymbol('.') && length == 2 && fTokens[start + 1].kind == Kind::Number)
		return Operand::Number;

	// 'x', _utf8mb4'x', DATE '2026-01-01'
	if (first.kind == Kind::Text)
		return length == 1 ? Operand::String : Operand::Constant;
	if (length == 2 && first.kind == Kind::Word && fTokens[start + 1].kind == Kind::Text)
		return Operand::String;

	if (first.IsSymbol('?') || first.IsSymbol('@') || first.IsSymbol(':'))
		return Operand::Placeholder;
	if (length == 1 && first.IsWord("NULL"))
		return Operand::Null;
	if (length == 1 && IsAnyWord(first, { "TRUE", "FALSE" }))
		return Operand::Number;
	return Operand::Constant;
}


// "name", "table.name" or "schema.table.name", and nothing else
std::optional<ColumnRef>
Parser::ReadColumn(int start, int end) const
{
	const int length = end - start;
	if ((length != 1 && length != 3 && length != 5) || !fTokens[start].IsName())
		return std::nullopt;
	for (int i = start + 1; i < end; i += 2) {
		if (!fTokens[i].IsSymbol('.') || !IsNameAfterDot(i + 1))
			return std::nullopt;
	}
	ColumnRef column{ std::nullopt, fTokens[end - 1].value };
	if (length >= 3)
		column.qualifier = fTokens[end - 3].value;
	return column;
}


// The columns an expression uses, or nothing when it has a subquery. A guess that is checked against the table later.
std::optional<std::vector<ColumnRef>>
Parser::FindColumns(int start, int end) const
{
	std::vector<ColumnRef> columns;
	int openCaseCount = 0;
	int i = start;
	while (i < end) {
		const SqlToken& token = fTokens[i];
		if (token.IsWord("SELECT"))
			return std::nullopt;

		// END is a word that columns can have as their name
		if (token.IsWord("CASE"))
			openCaseCount++;
		if (token.IsWord("END") && openCaseCount > 0) {
			openCaseCount--;
			i++;
			continue;
		}

		// @name, @@variable, :name
		if (token.IsSymbol('@') || token.IsSymbol(':')) {
			i++;
			i += IsSymbol(i, end, '@') ? 1 : 0;
			i += IsKind(i, end, Kind::Word) ? 1 : 0;
			continue;
		}
		if (token.IsWord("INTERVAL")) {
			i = SkipInterval(i, end, columns);
			continue;
		}

		// The type in CAST(x AS SIGNED), and a collation
		if (IsAnyWord(token, { "AS", "COLLATE" })) {
			i += 2;
			continue;
		}

		// DATE '2026-01-01'
		if (token.kind == Kind::Word && IsKind(i + 1, end, Kind::Text)) {
			i += 2;
			continue;
		}

		// Symbols, values, names of functions, and words such as AND and CASE
		if (!token.IsName() || IsSymbol(i + 1, end, '(')) {
			i++;
			continue;
		}

		// name, table.name or schema.table.name
		int nameEnd = i + 1;
		while (nameEnd + 1 < end && nameEnd - i < 4 && fTokens[nameEnd].IsSymbol('.') && IsNameAfterDot(nameEnd + 1))
			nameEnd += 2;
		ColumnRef column{ std::nullopt, fTokens[nameEnd - 1].value };
		if (nameEnd - i >= 3)
			column.qualifier = fTokens[nameEnd - 3].value;
		AddDistinct(columns, column);
		i = nameEnd;
	}
	return columns;
}


// INTERVAL <value> <unit>: the unit is no column, the value can be one
int
Parser::SkipInterval(int index, int end, std::vector<ColumnRef>& columns) const
{
	int i = index + 1;
	i += IsSymbol(i, end, '-') || IsSymbol(i, end, '+') ? 1 : 0;
	if (IsKind(i, end, Kind::Number) || IsKind(i, end, Kind::Text) || IsSymbol(i, end, '?')) {
		i++;
	} else if (i < end && fTokens[i].IsName()) {
		AddDistinct(columns, { std::nullopt, fTokens[i].value });
		i++;
	}
	return i + (IsKind(i, end, Kind::Word) ? 1 : 0);
}


// #pragma mark - Tokens


// The ")" that belongs to a "(", or -1
int
Parser::MatchingClose(int open) const
{
	for (int i = open + 1; i < fCount; i++) {
		if (fTokens[i].IsSymbol(')') && fDepth[i] == fDepth[open])
			return i;
	}
	return -1;
}


int
Parser::FindTop(int start, int end, const std::function<bool(int)>& isMatch) const
{
	for (int i = start; i < end; i++) {
		if (fDepth[i] == fDepth[start] && isMatch(i))
			return i;
	}
	return -1;
}


std::vector<Parser::Range>
Parser::SplitTop(int start, int end, const std::function<int(int)>& separatorLength) const
{
	std::vector<Range> parts;
	if (start >= end)
		return parts;
	int partStart = start;
	int i = start;
	while (i < end) {
		const int length = fDepth[i] == fDepth[start] ? separatorLength(i) : 0;
		if (length > 0 && i + length <= end) {
			parts.push_back({ partStart, i });
			partStart = i + length;
		}
		i += std::max(length, 1);
	}
	parts.push_back({ partStart, end });
	return parts;
}


std::vector<Parser::Range>
Parser::SplitAtCommas(int start, int end) const
{
	return SplitTop(start, end, [&](int i) { return fTokens[i].IsSymbol(',') ? 1 : 0; });
}

} // namespace


std::optional<QueryShape>
QueryShape::Parse(std::string_view statement)
{
	std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(statement);
	while (!tokens.empty() && tokens.back().IsSymbol(';'))
		tokens.pop_back();
	if (tokens.empty())
		return std::nullopt;

	Kind kind;
	if (tokens[0].IsWord("SELECT"))
		kind = Kind::Select;
	else if (tokens[0].IsWord("UPDATE"))
		kind = Kind::Update;
	else if (tokens[0].IsWord("DELETE"))
		kind = Kind::Delete;
	else
		return std::nullopt;
	return Parser(std::move(tokens)).Parse(kind);
}

} // namespace spyhop
