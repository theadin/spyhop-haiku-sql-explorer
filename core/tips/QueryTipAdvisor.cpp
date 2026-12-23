#include "core/tips/QueryTipAdvisor.h"

#include <algorithm>
#include <map>
#include <set>

#include "core/sql/SqlIdentifier.h"
#include "core/sql/SqlStatementCheck.h"
#include "core/text/Ascii.h"
#include "core/text/NumberText.h"
#include "core/tips/QueryShape.h"

namespace spyhop::QueryTipAdvisor {

namespace {

using Operand = ColumnPredicate::Operand;
using Operator = ColumnPredicate::Operator;
using Rule = QueryTip::Rule;
using Severity = QueryTip::Severity;
using Names = std::vector<std::string>;

// A table with fewer rows is fast to read as a whole
constexpr int64_t kSmallTableRows = 1000;

// From so many rows on, reading all of them is a warning. UPDATE and DELETE lock what they read, so theirs is lower.
constexpr int64_t kManyRows = 100000;
constexpr int64_t kManyRowsForChanges = 10000;

// Sorting fewer rows is no problem
constexpr int64_t kSortRows = 10000;

constexpr int64_t kLargeOffset = 10000;
constexpr int64_t kHugeOffset = 100000;

// What fits into an index of the old row formats: 767 bytes, with 4 for each character
constexpr int kMaxIndexedTextLength = 191;

// Both servers allow names of this length
constexpr size_t kMaxNameLength = 64;


// #pragma mark - Small helpers


bool
Contains(const Names& names, std::string_view name)
{
	return std::any_of(names.begin(), names.end(),
		[&](const std::string& known) { return Ascii::EqualsIgnoreCase(known, name); });
}


void
AddUnique(Names& names, const std::string& name)
{
	if (!Contains(names, name))
		names.push_back(name);
}


std::string
Join(const Names& names, const char* separator = ", ")
{
	std::string text;
	for (const std::string& name : names)
		text += (text.empty() ? "" : separator) + name;
	return text;
}


std::string
CountText(int64_t number)
{
	return NumberText::WithThousands(static_cast<uint64_t>(std::max<int64_t>(number, 0)));
}


// "varchar" for "varchar(20)"
std::string
BaseType(const std::string& type)
{
	size_t length = 0;
	while (length < type.size() && Ascii::IsLetter(type[length]))
		length++;
	return Ascii::ToLower(type.substr(0, length));
}


bool
IsAnyType(const std::string& type, std::initializer_list<const char*> names)
{
	const std::string base = BaseType(type);
	return std::any_of(names.begin(), names.end(), [&](const char* name) { return base == name; });
}


bool
IsCharType(const std::string& type)
{
	return IsAnyType(type, { "char", "varchar" });
}


bool
IsLongTextType(const std::string& type)
{
	return IsAnyType(type, { "tinytext", "text", "mediumtext", "longtext" });
}


bool
IsLargeType(const std::string& type)
{
	return IsLongTextType(type) || IsAnyType(type, { "tinyblob", "blob", "mediumblob", "longblob" });
}


// Types that a plain index cannot hold
bool
IsNotIndexable(const std::string& type)
{
	return IsAnyType(type, { "json", "geometry", "point", "linestring", "polygon", "multipoint", "multilinestring",
		"multipolygon", "geometrycollection", "geomcollection" });
}


// Columns with few different values
bool
HasFewValues(const std::string& type)
{
	return Ascii::StartsWithIgnoreCase(type, "tinyint(1)") || IsAnyType(type, { "bit", "bool", "boolean", "enum" });
}


bool
IsAccessType(const ExplainRow& row, std::string_view type)
{
	return Ascii::EqualsIgnoreCase(row.type, type);
}


bool
HasJoinBuffer(const ExplainRow& row)
{
	return Ascii::ContainsIgnoreCase(row.extra, "join buffer");
}


bool
IsTemporaryResult(const ExplainRow& row)
{
	return !row.table || row.table->starts_with('<');
}


bool
IsPrimary(const IndexDetail& index)
{
	return index.name == "PRIMARY";
}


bool
CanLookUp(const IndexDetail& index)
{
	return index.type != "FULLTEXT" && index.type != "SPATIAL";
}


// #pragma mark - The analysis


// A table of the query with what is known about it
struct Table {
	TableReference reference;

	// Empty when it could not be read
	std::optional<TableTuningInfo> info;

	// The row of the plan; null when there is none
	const ExplainRow* plan = nullptr;

	// The columns that are compared so that an index could find the rows: with =, IN, IS NULL or a join, and by range.
	// Both are empty when there are none.
	Names equalColumns;
	Names rangeColumns;

	// Something compares a column with a value, not only with a column of another table
	bool hasFilter = false;

	bool hasIndexTip = false;

	std::string
	Display() const
	{
		return reference.table + (reference.alias ? " " + *reference.alias : "");
	}

	const ColumnSummary*
	FindColumn(std::string_view name) const
	{
		for (const ColumnSummary& column : info->columns) {
			if (Ascii::EqualsIgnoreCase(column.name, name))
				return &column;
		}
		return nullptr;
	}

	// How many rows it has. Reading all of them counts them; otherwise it is the server's estimate, where 0 is unknown.
	std::optional<int64_t>
	RowCount() const
	{
		if (plan != nullptr && plan->rows && IsAccessType(*plan, "ALL"))
			return plan->rows;
		return info && info->rowEstimate.value_or(0) > 0 ? info->rowEstimate : std::nullopt;
	}

	bool IsSmall() const { return RowCount().value_or(kSmallTableRows) < kSmallTableRows; }
};


class Analysis {
public:
	Analysis(std::string_view statement, const QueryShape& shape) : fStatement(statement), fShape(shape) {}

	std::vector<QueryTip> Run(const std::optional<std::string>& defaultSchema, const TableReader& readTable,
		const Explainer& explain);

private:
	// The table and the column a name in the query stands for
	struct Resolution {
		// False when the tables are known and none of them has such a column, so the word was something else
		bool canBeColumn = true;
		// Null when it is not clear
		Table* table = nullptr;
		const ColumnSummary* column = nullptr;
	};

	void ReadTables(const std::optional<std::string>& defaultSchema, const TableReader& readTable);
	void ReadPlan(const Explainer& explain);
	Resolution Resolve(const ColumnRef& column);
	void CollectColumns();

	void CheckStatement();
	void CheckComparisons();

	void CheckIndexes();
	void AddMissingIndex(Table& table, int servedCount, const IndexDetail* servingIndex);
	int CountServed(const Table& table, const IndexDetail& index) const;
	void AddOrderColumns(const Table& table, Names& columns) const;
	std::optional<std::string> CreateIndexSql(const Table& table, const Names& columns, std::string* notes = nullptr) const;

	void CheckPlan();
	void AddScan(const ExplainRow& row, const Table* table);
	void AddSort(int64_t rowCount);

	bool
	IsManyRows(int64_t count) const
	{
		return count >= (fShape.kind == QueryShape::Kind::Select ? kManyRows : kManyRowsForChanges);
	}

	bool IsSelect() const { return fShape.kind == QueryShape::Kind::Select; }

	void
	Add(Rule rule, Severity severity, const std::string& title, const std::string& detail,
		const std::optional<std::string>& sql = std::nullopt)
	{
		fTips.push_back({ rule, severity, title, detail, sql });
	}

	const std::string_view fStatement;
	const QueryShape& fShape;
	std::vector<Table> fTables;
	std::vector<ExplainRow> fPlan;
	std::vector<QueryTip> fTips;
};


std::vector<QueryTip>
Analysis::Run(const std::optional<std::string>& defaultSchema, const TableReader& readTable, const Explainer& explain)
{
	ReadTables(defaultSchema, readTable);
	ReadPlan(explain);
	CollectColumns();
	CheckStatement();
	CheckComparisons();
	CheckIndexes();
	CheckPlan();
	if (fShape.hasUnion || fShape.hasSubquery || fShape.isPartial) {
		Add(Rule::NotAnalysed, Severity::Info, "Only the main query was checked",
			"Subqueries, derived tables and the parts of a UNION are not checked table by table, so tips about their conditions "
			"and indexes are missing. The execution plan covers the whole statement.");
	}

	// Without repeats, the most important first
	std::set<std::pair<Rule, std::string>> known;
	std::vector<QueryTip> tips;
	for (const QueryTip& tip : fTips) {
		if (known.emplace(tip.rule, tip.title).second)
			tips.push_back(tip);
	}
	std::stable_sort(tips.begin(), tips.end(),
		[](const QueryTip& left, const QueryTip& right) { return left.severity > right.severity; });
	return tips;
}


// #pragma mark - Looking things up


void
Analysis::ReadTables(const std::optional<std::string>& defaultSchema, const TableReader& readTable)
{
	// A table that is joined with itself is read once
	std::map<std::string, std::optional<TableTuningInfo>, Ascii::LessIgnoreCase> known;
	std::string failures;
	bool isSchemaMissing = false;
	for (const TableReference& reference : fShape.tables) {
		Table table;
		table.reference = reference;
		const std::string schema = reference.schema.value_or(defaultSchema.value_or(""));
		if (schema.empty()) {
			isSchemaMissing = true;
		} else {
			const std::string key = SqlIdentifier::Qualified(schema, reference.table);
			if (!known.contains(key)) {
				std::optional<TableTuningInfo>& info = known[key];
				try {
					info = readTable(schema, reference.table);
				} catch (const std::exception& error) {
					failures += (failures.empty() ? "" : "; ") + reference.table + ": " + error.what();
				}
			}
			table.info = known[key];
		}
		fTables.push_back(std::move(table));
	}

	if (!failures.empty()) {
		Add(Rule::MetadataFailed, Severity::Info, "The indexes of some tables could not be read",
			"Tips about indexes are missing for: " + failures);
	}
	if (isSchemaMissing) {
		Add(Rule::NotAnalysed, Severity::Info, "No schema is selected",
			"A table name has no schema in front of it and the tab has no schema, so its indexes were not checked. Select a "
			"schema or write schema.table.");
	}
}


void
Analysis::ReadPlan(const Explainer& explain)
{
	std::string_view statement = Ascii::Trim(fStatement);
	while (statement.ends_with(';'))
		statement = Ascii::Trim(statement.substr(0, statement.size() - 1));
	ExplainPlan plan;
	try {
		plan = explain("EXPLAIN " + std::string(statement));
	} catch (const std::exception& error) {
		plan.error = error.what();
	}
	if (!plan.rows) {
		Add(Rule::ExplainFailed, Severity::Info, "The server could not explain this statement", plan.error);
		return;
	}
	fPlan = std::move(*plan.rows);

	// The rows of the tables. A row of the main query is preferred to one of a subquery.
	const auto isMain = [](const ExplainRow& row) {
		return row.selectType == "SIMPLE" || row.selectType == "PRIMARY" || row.selectType == "UPDATE"
			|| row.selectType == "DELETE";
	};
	for (Table& table : fTables) {
		for (const ExplainRow& row : fPlan) {
			if (row.table && Ascii::EqualsIgnoreCase(*row.table, table.reference.Qualifier())
				&& (table.plan == nullptr || (isMain(row) && !isMain(*table.plan)))) {
				table.plan = &row;
			}
		}
	}
}


Analysis::Resolution
Analysis::Resolve(const ColumnRef& column)
{
	// With a table in front. It can be one of an outer query, a derived table, or one that could not be read.
	if (column.qualifier) {
		Table* named = nullptr;
		for (Table& table : fTables) {
			if (!Ascii::EqualsIgnoreCase(table.reference.Qualifier(), *column.qualifier))
				continue;
			if (named != nullptr)
				return {};
			named = &table;
		}
		if (named == nullptr || !named->info)
			return {};
		const ColumnSummary* found = named->FindColumn(column.column);
		return found != nullptr ? Resolution{ true, named, found } : Resolution{ false };
	}

	// Without one, it is clear when all tables are known and only one has such a column
	if (fShape.isPartial || std::any_of(fTables.begin(), fTables.end(), [](const Table& table) { return !table.info; }))
		return {};
	Resolution resolution{ false };
	for (Table& table : fTables) {
		if (const ColumnSummary* found = table.FindColumn(column.column)) {
			if (resolution.table != nullptr)
				return {};
			resolution = { true, &table, found };
		}
	}
	return resolution;
}


void
Analysis::CollectColumns()
{
	for (const ColumnPredicate& predicate : fShape.predicates) {
		const Resolution resolution = Resolve(predicate.column);
		if (resolution.table == nullptr)
			continue;
		Table& table = *resolution.table;

		// A comparison with another column of the same table filters its rows, but cannot be looked up
		const bool isWithinTable = predicate.otherColumn && Resolve(*predicate.otherColumn).table == &table;
		if (predicate.compared != Operand::Column || isWithinTable)
			table.hasFilter = true;
		if (predicate.isInOrGroup || predicate.isWrapped || isWithinTable)
			continue;

		switch (predicate.comparison) {
			case Operator::Equal:
			case Operator::NullSafeEqual:
			case Operator::InList:
			case Operator::IsNull:
				AddUnique(table.equalColumns, resolution.column->name);
				break;
			case Operator::Range:
			case Operator::LikePrefix:
				AddUnique(table.rangeColumns, resolution.column->name);
				break;
			default:
				break;
		}
	}
	for (Table& table : fTables)
		std::erase_if(table.rangeColumns, [&](const std::string& name) { return Contains(table.equalColumns, name); });
}


// #pragma mark - Tips from the text


void
Analysis::CheckStatement()
{
	// SELECT * is fine for a single table without large columns
	if (IsSelect() && fShape.selectsStar) {
		const bool hasLargeColumns = std::any_of(fTables.begin(), fTables.end(), [](const Table& table) {
			return table.info && std::any_of(table.info->columns.begin(), table.info->columns.end(),
				[](const ColumnSummary& column) { return IsLargeType(column.dataType); });
		});
		if (fTables.size() > 1 || hasLargeColumns) {
			Add(Rule::SelectStar, Severity::Info, "SELECT * reads every column",
				"A query over several tables, or over tables with large TEXT or BLOB columns, moves a lot of data it may not need. "
				"Listing only the columns you use is faster, and lets the server answer from an index alone when the index has "
				"them all.");
		}
	}

	const int64_t offset = IsSelect() ? fShape.offset.value_or(0) : 0;
	if (offset >= kLargeOffset) {
		Add(Rule::LargeOffset, offset >= kHugeOffset ? Severity::Warning : Severity::Suggestion,
			"A large offset (" + CountText(offset) + ") makes every page slower",
			"The server reads " + CountText(offset) + " rows only to skip them. Remember the last value of the sort column and "
			"continue from it instead (WHERE id > :last_id ORDER BY id LIMIT 20).");
	}
	if (offset > 0 && !fShape.hasOrderBy) {
		Add(Rule::OffsetWithoutOrder, Severity::Suggestion, "An offset without ORDER BY",
			"Without ORDER BY the server may return the rows in any order, and in another one next time, so pages can repeat or "
			"skip rows. Add an ORDER BY on a unique column.");
	}

	if (fShape.hasNotInSubquery) {
		Add(Rule::NotInSubquery, Severity::Info, "NOT IN (SELECT ...) needs care",
			"If the subquery returns even one NULL, NOT IN matches no row at all. NOT EXISTS, or LEFT JOIN ... WHERE other.id IS "
			"NULL, handle NULL the way people expect, and are often faster.");
	}
	if (fShape.isOrderedByRand) {
		Add(Rule::OrderByRand, Severity::Suggestion, "ORDER BY RAND() sorts every row",
			"The server computes a random number for every row and sorts them all, even with a LIMIT. For a random row, pick a "
			"random id first and read only that.");
	}
	if (fShape.isUnionDistinct) {
		Add(Rule::UnionAllHint, Severity::Info, "UNION removes duplicate rows",
			"UNION builds a temporary table to remove duplicates. If the parts cannot return the same row, or duplicates do not "
			"matter, UNION ALL skips that work.");
	}

	for (const std::vector<ColumnRef>& group : fShape.orGroups) {
		if (group.size() < 2)
			continue;
		Names names;
		for (const ColumnRef& column : group)
			names.push_back(column.Text());
		Add(Rule::OrAcrossColumns, Severity::Suggestion, "OR over different columns (" + Join(names) + ")",
			"A condition like a = 1 OR b = 2 cannot be answered from one index, so the server often reads the whole table. Two "
			"SELECTs joined by UNION ALL, one per condition, let each use its own index.");
		break;
	}

	if (!IsSelect() && !fShape.hasWhere) {
		int64_t rowCount = 0;
		for (const ExplainRow& row : fPlan)
			rowCount = IsTemporaryResult(row) ? rowCount : std::max(rowCount, row.rows.value_or(0));
		std::string detail = "Check that this is really meant.";
		if (rowCount >= kManyRowsForChanges) {
			detail += " It touches about " + CountText(rowCount) + " rows: doing it in batches (with LIMIT, repeated until nothing "
				"changes) keeps the locks short.";
		}
		Add(Rule::ChangeWithoutWhere, Severity::Warning, std::string(fShape.kind == QueryShape::Kind::Update ? "UPDATE" : "DELETE")
			+ " without WHERE changes every row", detail);
	}
}


void
Analysis::CheckComparisons()
{
	for (const ColumnPredicate& predicate : fShape.predicates) {
		const Resolution resolution = Resolve(predicate.column);
		if (!resolution.canBeColumn)
			continue;
		const Table* table = resolution.table;
		const std::string name = table == nullptr ? predicate.column.Text()
			: table->reference.Qualifier() + "." + resolution.column->name;

		// A mistake, however small the table is
		if (predicate.compared == Operand::Null
			&& (predicate.comparison == Operator::Equal || predicate.comparison == Operator::NotEqual)) {
			Add(Rule::NullComparison, Severity::Warning, name + " compared to NULL with = or <>",
				"Comparing with NULL using = or <> is never true, so this condition matches no row. Use IS NULL or IS NOT NULL.");
		}

		// The others are about speed
		if (table != nullptr && table->IsSmall())
			continue;

		// The expression may be the one an index is on
		const bool hasExpressionIndex = table != nullptr
			&& std::any_of(table->info->indexes.begin(), table->info->indexes.end(), [](const IndexDetail& index) {
				return std::any_of(index.parts.begin(), index.parts.end(),
					[](const IndexDetail::Part& part) { return part.IsExpression(); });
			});
		if (predicate.isWrapped && !hasExpressionIndex) {
			Add(Rule::FunctionOnColumn, Severity::Suggestion, name + " is inside a function or calculation",
				"The server cannot use an index on a column that is wrapped in a function or a calculation (DATE(created) = "
				"'2026-01-01', price + 1 = 5), so it reads every row. Compare the bare column instead, for example created >= "
				"'2026-01-01' AND created < '2026-01-02'. If you must keep the expression, index a generated column that holds "
				"it, or on MySQL 8 the expression itself.");
		}
		if (predicate.comparison == Operator::LikeLeadingWildcard) {
			Add(Rule::LeadingWildcard, Severity::Suggestion, name + " LIKE starts with a wildcard",
				"A pattern that starts with % or _ cannot use an index, so every row is checked. If the text can start with fixed "
				"characters, put the wildcard at the end only. For searching words inside text, a FULLTEXT index with MATCH ... "
				"AGAINST is much faster.");
		}

		// The server converts every stored text to a number
		const bool canConvert = predicate.comparison == Operator::Equal || predicate.comparison == Operator::NullSafeEqual
			|| predicate.comparison == Operator::InList || predicate.comparison == Operator::Range
			|| predicate.comparison == Operator::NotEqual;
		if (canConvert && !predicate.isWrapped && predicate.compared == Operand::Number && resolution.column != nullptr
			&& (IsCharType(resolution.column->dataType) || IsLongTextType(resolution.column->dataType))) {
			Add(Rule::ImplicitConversion, Severity::Suggestion, name + " is text but compared with a number",
				resolution.column->name + " is " + resolution.column->dataType + ". Comparing a text column with a number makes the "
				"server convert every stored value to a number, so an index on it is not used (and values like '1x' and '1' "
				"compare as equal). Write the value as text: column = '123'.");
		}
	}
}


// #pragma mark - Missing indexes


void
Analysis::CheckIndexes()
{
	for (Table& table : fTables) {
		if (!table.info || table.info->isView || (table.equalColumns.empty() && table.rangeColumns.empty()))
			continue;

		// The index that serves the most columns. A unique key with a value for every column finds one row, which is enough.
		int servedCount = 0;
		const IndexDetail* servingIndex = nullptr;
		bool isUniqueKeyKnown = false;
		for (const IndexDetail& index : table.info->indexes) {
			if (!CanLookUp(index))
				continue;
			if (const int count = CountServed(table, index); count > servedCount) {
				servedCount = count;
				servingIndex = &index;
			}
			isUniqueKeyKnown = isUniqueKeyKnown || (index.isUnique && !index.parts.empty()
				&& std::all_of(index.parts.begin(), index.parts.end(), [&](const IndexDetail::Part& part) {
					return !part.IsExpression() && !part.prefixLength && Contains(table.equalColumns, part.column);
				}));
		}
		if (isUniqueKeyKnown || servedCount >= std::max(static_cast<int>(table.equalColumns.size()), 1))
			continue;

		if (const ExplainRow* plan = table.plan) {
			// The server knows better when it uses an index, or could
			const bool isScan = IsAccessType(*plan, "ALL") || IsAccessType(*plan, "index");
			if ((plan->key && !isScan) || plan->possibleKeys)
				continue;

			// The first table of a join is read completely anyway; the index belongs on the other one
			if (!table.hasFilter && IsAccessType(*plan, "ALL") && !HasJoinBuffer(*plan))
				continue;
		}

		if (table.IsSmall()) {
			Add(Rule::SmallTable, Severity::Info, table.Display() + " is small",
				table.Display() + " has only about " + CountText(*table.RowCount()) + " rows, so reading all of them is fast and a "
				"missing index hardly matters. It will matter if the table grows.");
			continue;
		}
		AddMissingIndex(table, servedCount, servingIndex);
		table.hasIndexTip = true;
	}
}


void
Analysis::AddMissingIndex(Table& table, int servedCount, const IndexDetail* servingIndex)
{
	const TableTuningInfo& info = *table.info;
	Names compared = table.equalColumns;
	compared.insert(compared.end(), table.rangeColumns.begin(), table.rangeColumns.end());

	// No index at all, one that has a column in the wrong place, or one for only some of the columns
	std::string title;
	std::string detail;
	if (servedCount == 0) {
		title = table.Display() + (compared.size() == 1 ? ": column " + compared[0] + " has no index"
			: ": no index starts with " + Join(compared));
		const auto buried = std::find_if(info.indexes.begin(), info.indexes.end(), [&](const IndexDetail& index) {
			return CanLookUp(index) && index.parts.size() > 1 && std::any_of(index.parts.begin() + 1, index.parts.end(),
				[&](const IndexDetail::Part& part) { return !part.IsExpression() && Contains(compared, part.column); });
		});
		detail = buried != info.indexes.end()
			? "Index " + buried->name + " contains " + Join(compared) + ", but not as its first column. The server can only use an "
				"index from its first column onward, so this query cannot use it. "
			: "No index of " + table.Display() + " starts with " + Join(compared) + ", so the server has to read the table to find "
				"the rows. ";
	} else {
		title = table.Display() + ": no single index covers " + Join(compared);
		detail = "Index " + servingIndex->name + " only covers " + std::to_string(servedCount) + " of the compared columns ("
			+ Join(compared) + "). One index on all of them lets the server narrow down the rows in one step. ";
	}

	// What the plan says
	Severity severity = Severity::Suggestion;
	if (table.plan != nullptr && table.plan->rows && IsAccessType(*table.plan, "ALL")) {
		detail += "EXPLAIN confirms it: the server reads the whole table (about " + CountText(*table.plan->rows) + " rows)"
			+ (HasJoinBuffer(*table.plan) ? ", again for the rows of the tables before it (join buffer). " : ". ");
		if (IsManyRows(*table.plan->rows))
			severity = Severity::Warning;
	}
	if (!IsSelect()) {
		detail += "An UPDATE or DELETE without an index scans the table, and InnoDB can lock every row it reads, which may block "
			"other sessions. ";
	}

	// The new index: one range column at most, because nothing behind it is used. Without one, the columns of the ORDER BY
	// spare the sort, which counts when a LIMIT ends the reading early.
	Names columns = table.equalColumns;
	if (!table.rangeColumns.empty())
		columns.push_back(table.rangeColumns[0]);
	else if (fShape.hasLimit)
		AddOrderColumns(table, columns);
	std::string notes;
	const std::optional<std::string> sql = CreateIndexSql(table, columns, &notes);
	if (sql) {
		for (const IndexDetail& index : info.indexes) {
			// An index that is the beginning of the new one
			bool isReplaced = !IsPrimary(index) && !index.isUnique && CanLookUp(index) && index.parts.size() < columns.size();
			for (size_t i = 0; i < index.parts.size() && isReplaced; i++)
				isReplaced = Ascii::EqualsIgnoreCase(index.parts[i].column, columns[i]);
			if (isReplaced) {
				detail += "The new index would also make " + index.name + " unnecessary. ";
				break;
			}
		}
		const ColumnSummary* first = table.FindColumn(columns[0]);
		if (columns.size() == 1 && first != nullptr && HasFewValues(first->dataType)) {
			detail += columns[0] + " has few distinct values (" + first->dataType + "), so an index on it alone may not help much. ";
		}
	}
	detail += notes;
	Add(Rule::MissingIndex, severity, title, std::string(Ascii::Trim(detail)), sql);
}


// How many of the compared columns an index finds rows by, from its first column on
int
Analysis::CountServed(const Table& table, const IndexDetail& index) const
{
	// InnoDB puts the primary key behind the columns of every other index
	std::vector<IndexDetail::Part> parts = index.parts;
	for (const IndexDetail& other : table.info->indexes) {
		if (IsPrimary(other) && !IsPrimary(index))
			parts.insert(parts.end(), other.parts.begin(), other.parts.end());
	}

	int count = 0;
	Names seen;
	for (const IndexDetail::Part& part : parts) {
		if (part.IsExpression())
			break;
		if (Contains(seen, part.column))
			continue;
		seen.push_back(part.column);
		if (Contains(table.equalColumns, part.column)) {
			count++;
			continue;
		}

		// A range is the last thing an index can serve. A hash cannot serve one at all.
		if (index.type != "HASH" && Contains(table.rangeColumns, part.column))
			count++;
		break;
	}
	return count;
}


// Adds the columns of the ORDER BY when all of them are plain columns of the table and go in the same direction
void
Analysis::AddOrderColumns(const Table& table, Names& columns) const
{
	Names names;
	for (const QueryShape::OrderItem& item : fShape.orderBy) {
		const ColumnSummary* column = table.FindColumn(item.column.column);
		const bool belongsHere = !item.column.qualifier
			|| Ascii::EqualsIgnoreCase(*item.column.qualifier, table.reference.Qualifier());
		if (column == nullptr || !belongsHere || item.isDescending != fShape.orderBy[0].isDescending)
			return;
		names.push_back(column->name);
	}
	for (const std::string& name : names)
		AddUnique(columns, name);
}


// Empty when no column can be indexed. The notes say what was left out or shortened.
std::optional<std::string>
Analysis::CreateIndexSql(const Table& table, const Names& columns, std::string* notes) const
{
	const TableTuningInfo& info = *table.info;
	const std::string rowFormat = Ascii::ToUpper(info.rowFormat.value_or(""));
	const auto note = [&](const std::string& text) {
		if (notes != nullptr)
			*notes += text + " ";
	};

	Names parts;
	std::string name = "idx_" + info.table;
	for (const std::string& columnName : columns) {
		const ColumnSummary* column = table.FindColumn(columnName);
		if (column == nullptr)
			continue;
		const std::string& type = column->dataType;
		if (IsNotIndexable(type)) {
			note(column->name + " (" + type + ") cannot be indexed directly, so it is left out.");
			continue;
		}

		// Some types need a length
		std::string part = SqlIdentifier::Quote(column->name);
		const size_t bracket = type.find('(');
		const int length = IsCharType(type) && bracket != std::string::npos ? std::atoi(type.c_str() + bracket + 1) : 0;
		if (IsLargeType(type)) {
			part += "(100)";
			note(column->name + " is " + type + ", so only its beginning is indexed (a length is required).");
		} else if (length > kMaxIndexedTextLength && (rowFormat == "COMPACT" || rowFormat == "REDUNDANT")) {
			part += "(" + std::to_string(kMaxIndexedTextLength) + ")";
			note(column->name + " is long and the table uses the " + *info.rowFormat + " row format, so only its first "
				+ std::to_string(kMaxIndexedTextLength) + " characters are indexed.");
		}
		parts.push_back(part);
		name += "_" + column->name;
	}
	if (parts.empty())
		return std::nullopt;

	// A plain name of the length the servers allow
	for (char& character : name) {
		if (!Ascii::IsLetter(character) && !Ascii::IsDigit(character))
			character = '_';
	}
	return "CREATE INDEX " + SqlIdentifier::Quote(name.substr(0, kMaxNameLength)) + " ON "
		+ SqlIdentifier::Qualified(info.schema, info.table) + " (" + Join(parts) + ");";
}


// #pragma mark - Tips from the plan


void
Analysis::CheckPlan()
{
	bool hasSortTip = false;
	for (const ExplainRow& row : fPlan) {
		const Table* table = nullptr;
		for (const Table& candidate : fTables) {
			if (row.table && Ascii::EqualsIgnoreCase(candidate.reference.Qualifier(), *row.table))
				table = &candidate;
		}
		const int64_t rowCount = row.rows.value_or(0);
		const auto says = [&](std::string_view text) { return Ascii::ContainsIgnoreCase(row.extra, text); };

		// The whole table is read. That is fine for the first table of a join, without any condition, and when a LIMIT ends
		// the reading after a few rows.
		if (!IsTemporaryResult(row) && IsAccessType(row, "ALL") && !(table != nullptr && table->hasIndexTip)) {
			const bool readsFewRows = fShape.hasLimit && !fShape.hasWhere && !fShape.hasOrderBy && !fShape.hasGroupBy;
			const bool hasComparisons
				= table != nullptr && (table->hasFilter || !table->equalColumns.empty() || !table->rangeColumns.empty());
			const bool isUnfiltered = !fShape.hasWhere || (hasComparisons && !table->hasFilter);
			if (!readsFewRows && (HasJoinBuffer(row) || !isUnfiltered) && rowCount >= kSmallTableRows)
				AddScan(row, table);
		}

		if (!IsTemporaryResult(row) && IsAccessType(row, "index") && fShape.hasWhere && !fShape.hasLimit
			&& rowCount >= kManyRows) {
			Add(Rule::FullIndexScan, Severity::Suggestion, *row.table + ": the whole index is read",
				"The server reads the entire index " + row.key.value_or("") + " (about " + CountText(rowCount) + " entries) to apply "
				"the condition. An index that starts with the compared columns would find the rows directly.");
		}
		if (!hasSortTip && says("Using filesort") && rowCount >= kSortRows) {
			hasSortTip = true;
			AddSort(rowCount);
		}
		if (says("Using temporary") && rowCount >= kSortRows) {
			Add(Rule::TemporaryTable, Severity::Suggestion, "The server builds a temporary table",
				"GROUP BY, DISTINCT and some sorts need a temporary table when no index delivers the rows in the needed order. An "
				"index on the GROUP BY or DISTINCT columns, in that order and behind the columns compared with =, can avoid it.");
		}
		if (says("Impossible") || says("no matching row")) {
			Add(Rule::ImpossibleWhere, Severity::Info, "The server found that no row can match",
				"EXPLAIN reports \"" + row.extra + "\": the conditions can never be true, or a row that was looked up does not "
				"exist, so the query returns nothing. Check the values in the WHERE.");
		}
		if (Ascii::ContainsIgnoreCase(row.selectType, "DEPENDENT")) {
			Add(Rule::DependentSubquery, Severity::Suggestion, "A subquery runs once for every outer row",
				"The plan shows a dependent subquery: it uses a column of the outer query, so the server evaluates it again for each "
				"row. Rewriting it as a JOIN, or as EXISTS with an index on the joined column, lets the server do it in one pass.");
		}
	}
}


void
Analysis::AddScan(const ExplainRow& row, const Table* table)
{
	const int64_t rowCount = row.rows.value_or(0);
	const Severity severity = IsManyRows(rowCount) ? Severity::Warning : Severity::Suggestion;

	// There is an index, but reading everything looked cheaper
	if (row.possibleKeys) {
		std::optional<std::string> analyze;
		if (table != nullptr && table->info)
			analyze = "ANALYZE TABLE " + SqlIdentifier::Qualified(table->info->schema, table->info->table) + ";";
		Add(Rule::IndexNotChosen, severity, *row.table + ": an index exists but is not used",
			"The server could use " + *row.possibleKeys + " but chose to read the whole table (about " + CountText(rowCount)
			+ " rows). That usually means the condition matches a large part of the table, or the table statistics are out of "
			"date: ANALYZE TABLE refreshes them. A more selective condition, or an index that fits the whole condition, would help.",
			analyze);
		return;
	}

	std::string detail = "The server reads every row of " + *row.table + " (about " + CountText(rowCount) + " rows). ";
	if (HasJoinBuffer(row)) {
		detail += "It reads the table again for the rows of the tables before it (join buffer): an index on the joined column is "
			"what is missing. ";
	}
	Add(Rule::FullScan, severity, *row.table + ": the whole table is read",
		detail + "No index can be used for the conditions, or they compare columns in a way an index cannot serve.");
}


void
Analysis::AddSort(int64_t rowCount)
{
	// An index with the columns compared with = and then those of the ORDER BY gives the rows in order. A range column would
	// break the order.
	std::optional<std::string> sql;
	for (const Table& table : fTables) {
		const bool ownsOrder = table.info && !table.info->isView && !fShape.orderBy.empty()
			&& std::all_of(fShape.orderBy.begin(), fShape.orderBy.end(), [&](const QueryShape::OrderItem& item) {
				return !item.column.qualifier || Ascii::EqualsIgnoreCase(*item.column.qualifier, table.reference.Qualifier());
			});
		if (!ownsOrder)
			continue;
		Names columns = table.equalColumns;
		AddOrderColumns(table, columns);
		if (table.rangeColumns.empty() && columns.size() > table.equalColumns.size())
			sql = CreateIndexSql(table, columns);
		break;
	}
	Add(Rule::Filesort, Severity::Suggestion, "The rows are sorted without an index",
		"The server collects about " + CountText(rowCount) + " rows and sorts them itself (\"Using filesort\") because no index "
		"gives them in the ORDER BY order. An index on the compared columns followed by the ORDER BY columns lets it read the "
		"rows already sorted, and stop early with a LIMIT.", sql);
}

} // namespace


std::optional<std::string>
CheckSupported(std::string_view statement)
{
	// EXPLAIN is put in front of the text, so a second statement in it would really run
	if (!SqlStatementCheck::IsSingleStatement(statement)) {
		return "Tips work on one statement at a time. Select a single statement, or put the caret in it. A /*! ... */ comment "
			"inside the statement is not allowed.";
	}
	if (!QueryShape::Parse(statement))
		return "Tips work with SELECT, UPDATE and DELETE statements.";
	return std::nullopt;
}


std::vector<QueryTip>
Analyze(std::string_view statement, const std::optional<std::string>& defaultSchema, const TableReader& readTable,
	const Explainer& explain)
{
	if (const std::optional<std::string> reason = CheckSupported(statement))
		return { { Rule::Unsupported, Severity::Info, "This statement is not analysed", *reason } };
	const QueryShape shape = *QueryShape::Parse(statement);
	return Analysis(statement, shape).Run(defaultSchema, readTable, explain);
}

} // namespace spyhop::QueryTipAdvisor
