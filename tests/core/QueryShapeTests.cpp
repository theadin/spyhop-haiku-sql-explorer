// Tests of what is read from the text of a query, ported from QueryShapeParserTests.cs of the C# version
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/tips/QueryShape.h"

using namespace spyhop;
using Operand = ColumnPredicate::Operand;
using Operator = ColumnPredicate::Operator;

namespace {

QueryShape
Parse(const std::string& sql)
{
	const std::optional<QueryShape> shape = QueryShape::Parse(sql);
	REQUIRE(shape.has_value());
	return *shape;
}


// The one comparison of a condition
ColumnPredicate
OnlyPredicate(const std::string& condition)
{
	const QueryShape shape = Parse("SELECT * FROM t WHERE " + condition);
	REQUIRE(shape.predicates.size() == 1);
	return shape.predicates[0];
}


// "a b c"
std::string
ColumnsOf(const std::vector<ColumnPredicate>& predicates)
{
	std::string text;
	for (const ColumnPredicate& predicate : predicates)
		text += (text.empty() ? "" : " ") + predicate.column.Text();
	return text;
}


std::string
TablesOf(const QueryShape& shape)
{
	std::string text;
	for (const TableReference& table : shape.tables)
		text += (text.empty() ? "" : " ") + table.table;
	return text;
}


int
CountJoined(const QueryShape& shape)
{
	return static_cast<int>(std::count_if(shape.predicates.begin(), shape.predicates.end(),
		[](const ColumnPredicate& predicate) { return predicate.isFromJoin; }));
}

} // namespace


TEST_CASE("Query shape: which statements are read")
{
	for (const char* sql : { "INSERT INTO t VALUES (1)", "WITH x AS (SELECT 1) SELECT * FROM x",
			"(SELECT 1) UNION (SELECT 2)", "DROP TABLE t", "" }) {
		CAPTURE(sql);
		CHECK_FALSE(QueryShape::Parse(sql).has_value());
	}
	CHECK(Parse("SELECT * FROM t WHERE a = 1;").kind == QueryShape::Kind::Select);
	CHECK(Parse("UPDATE t SET a = 1").kind == QueryShape::Kind::Update);
	CHECK(Parse("DELETE FROM t").kind == QueryShape::Kind::Delete);
}

TEST_CASE("Query shape: operators")
{
	const std::pair<const char*, Operator> cases[] = {
		{ "a = 1", Operator::Equal }, { "a <=> 1", Operator::NullSafeEqual }, { "a > 1", Operator::Range },
		{ "a >= 1", Operator::Range }, { "a < 1", Operator::Range }, { "a <= 1", Operator::Range },
		{ "5 < a", Operator::Range }, { "a <> 1", Operator::NotEqual }, { "a != 1", Operator::NotEqual },
		{ "a BETWEEN 1 AND 5", Operator::Range }, { "a NOT BETWEEN 1 AND 5", Operator::Other },
		{ "a IN (1, 2)", Operator::InList }, { "a NOT IN (1, 2)", Operator::NotInList }, { "a IS NULL", Operator::IsNull },
		{ "a IS NOT NULL", Operator::Other }, { "a LIKE 'x%'", Operator::LikePrefix },
		{ "a LIKE '%x'", Operator::LikeLeadingWildcard }, { "a LIKE '_x'", Operator::LikeLeadingWildcard },
		{ "a LIKE CONCAT('%', ?)", Operator::LikeLeadingWildcard }, { "a LIKE ?", Operator::LikeUnknown },
		{ "a NOT LIKE 'x%'", Operator::Other }, { "a REGEXP 'x'", Operator::Other }, { "NOT a = 1", Operator::Other },
	};
	for (const auto& [condition, expected] : cases) {
		CAPTURE(condition);
		const ColumnPredicate predicate = OnlyPredicate(condition);
		CHECK(predicate.column.Text() == "a");
		CHECK(predicate.comparison == expected);
	}
}

TEST_CASE("Query shape: a column in an expression is wrapped")
{
	// The arrow of JSON and a bit shift are no comparisons
	const std::pair<const char*, const char*> wrapped[] = {
		{ "data->>'$.k' = 'v'", "data" }, { "flags >> 2 = 1", "flags" }, { "DATE(c) = '2026-01-01'", "c" },
		{ "LOWER(name) = 'x'", "name" }, { "price + 1 = 5", "price" }, { "YEAR(t.created) > 2020", "t.created" },
		{ "CAST(code AS SIGNED) = 5", "code" }, { "CASE WHEN a = 1 THEN 2 ELSE 3 END = 2", "a" },
	};
	for (const auto& [condition, column] : wrapped) {
		CAPTURE(condition);
		const ColumnPredicate predicate = OnlyPredicate(condition);
		CHECK(predicate.column.Text() == column);
		CHECK(predicate.isWrapped);
	}
	for (const char* condition : { "a = 1", "a = DATE(NOW())", "a > NOW() - INTERVAL 7 DAY", "a = 1 + 2" }) {
		CAPTURE(condition);
		const ColumnPredicate predicate = OnlyPredicate(condition);
		CHECK(predicate.column.Text() == "a");
		CHECK_FALSE(predicate.isWrapped);
	}
}

TEST_CASE("Query shape: what a column is compared to")
{
	const std::pair<const char*, Operand> cases[] = {
		{ "a = 5", Operand::Number }, { "a = -5", Operand::Number }, { "a = 1.5", Operand::Number },
		{ "a = 0x1F", Operand::Number }, { "a = TRUE", Operand::Number }, { "a = 'x'", Operand::String },
		{ "a = _utf8mb4'x'", Operand::String }, { "a = DATE '2026-01-01'", Operand::String },
		{ "a = ?", Operand::Placeholder }, { "a = @v", Operand::Placeholder }, { "a = :p", Operand::Placeholder },
		{ "a = $1", Operand::Placeholder }, { "a = NULL", Operand::Null }, { "a = NOW()", Operand::Constant },
		{ "a = (SELECT MAX(x) FROM u)", Operand::Subquery }, { "a IN (1, 2, 3)", Operand::Number },
		{ "a IN ('x', 'y')", Operand::String }, { "a BETWEEN 1 AND 5", Operand::Number }, { "5 = a", Operand::Number },
	};
	for (const auto& [condition, expected] : cases) {
		CAPTURE(condition);
		const ColumnPredicate predicate = OnlyPredicate(condition);
		CHECK(predicate.column.Text() == "a");
		CHECK(predicate.compared == expected);
	}
	CHECK(OnlyPredicate("`o`.`status` = 'x'").column.Text() == "o.status");
	CHECK(OnlyPredicate("shop.o.status = 'x'").column.Text() == "o.status");
}

TEST_CASE("Query shape: two columns are reported from both sides")
{
	const QueryShape shape = Parse("SELECT * FROM a, b WHERE a.id = b.a_id");
	REQUIRE(ColumnsOf(shape.predicates) == "a.id b.a_id");
	CHECK(shape.predicates[0].compared == Operand::Column);
	CHECK(shape.predicates[0].otherColumn->Text() == "b.a_id");
	CHECK(shape.predicates[1].otherColumn->Text() == "a.id");
	CHECK(CountJoined(shape) == 0);
}

TEST_CASE("Query shape: AND, OR and parentheses")
{
	const auto orColumns = [](const QueryShape& shape) {
		std::string text;
		for (const ColumnPredicate& predicate : shape.predicates)
			text += predicate.isInOrGroup ? predicate.column.column : "";
		return text;
	};

	const QueryShape all = Parse("SELECT * FROM t WHERE a = 1 AND b = 2 && c = 3");
	CHECK(ColumnsOf(all.predicates) == "a b c");
	CHECK(orColumns(all) == "");
	CHECK_FALSE(all.hasTopLevelOr);

	const QueryShape between = Parse("SELECT * FROM t WHERE a BETWEEN 1 AND 5 AND b = 2");
	REQUIRE(ColumnsOf(between.predicates) == "a b");
	CHECK(between.predicates[0].comparison == Operator::Range);

	for (const char* condition : { "a = 1 OR b = 2", "a = 1 || b = 2", "a = 1 XOR b = 2" }) {
		CAPTURE(condition);
		const QueryShape shape = Parse(std::string("SELECT * FROM t WHERE ") + condition);
		CHECK(shape.hasTopLevelOr);
		CHECK(orColumns(shape) == "ab");
		REQUIRE(shape.orGroups.size() == 1);
		CHECK(shape.orGroups[0].size() == 2);
	}

	const QueryShape inner = Parse("SELECT * FROM t WHERE (a = 1 OR b = 2) AND c = 3");
	CHECK_FALSE(inner.hasTopLevelOr);
	CHECK(inner.orGroups.size() == 1);
	CHECK(orColumns(inner) == "ab");
	CHECK(ColumnsOf(inner.predicates) == "a b c");

	// The same column twice
	const QueryShape same = Parse("SELECT * FROM t WHERE a = 1 OR a = 2");
	REQUIRE(same.orGroups.size() == 1);
	CHECK(same.orGroups[0].size() == 1);

	const QueryShape nested = Parse("SELECT * FROM t WHERE a = 1 AND (b = 2 AND (c = 3))");
	CHECK(ColumnsOf(nested.predicates) == "a b c");
	CHECK(orColumns(nested) == "");
	CHECK(orColumns(Parse("SELECT * FROM t WHERE NOT (a = 1 AND b = 2)")) == "ab");
}

TEST_CASE("Query shape: subqueries, texts and comments")
{
	// The conditions of a subquery are not those of the query
	const QueryShape in = Parse("SELECT * FROM t WHERE a IN (SELECT x FROM u WHERE y = 1)");
	REQUIRE(ColumnsOf(in.predicates) == "a");
	CHECK(in.predicates[0].comparison == Operator::InList);
	CHECK(in.predicates[0].compared == Operand::Subquery);
	CHECK(in.hasInSubquery);
	CHECK_FALSE(in.hasNotInSubquery);
	CHECK(in.hasSubquery);

	const QueryShape notIn = Parse("SELECT * FROM t WHERE a NOT IN (SELECT x FROM u)");
	CHECK(notIn.hasNotInSubquery);
	CHECK_FALSE(notIn.hasInSubquery);

	const QueryShape exists = Parse("SELECT * FROM t WHERE EXISTS (SELECT 1 FROM u WHERE u.id = t.id)");
	CHECK(exists.predicates.empty());
	CHECK(exists.hasSubquery);

	const QueryShape quoted = Parse("SELECT * FROM t WHERE a = 'x WHERE b = 2 OR c' -- OR d = 4");
	CHECK(ColumnsOf(quoted.predicates) == "a");
	CHECK_FALSE(quoted.hasTopLevelOr);
	CHECK(quoted.orGroups.empty());
}

TEST_CASE("Query shape: tables and joins")
{
	const QueryShape join = Parse("SELECT * FROM orders o JOIN customers AS c ON o.customer_id = c.id WHERE c.name = 'x'");
	REQUIRE(TablesOf(join) == "orders customers");
	CHECK(join.tables[0].Qualifier() == "o");
	CHECK(join.tables[1].Qualifier() == "c");
	CHECK(join.predicates.size() == 3);
	CHECK(CountJoined(join) == 2);
	CHECK_FALSE(join.isPartial);

	const QueryShape withSchema = Parse("SELECT * FROM `shop`.`orders`");
	REQUIRE(TablesOf(withSchema) == "orders");
	CHECK(withSchema.tables[0].schema == "shop");

	const QueryShape usingColumns = Parse("SELECT * FROM a JOIN b USING (id, x)");
	CHECK(ColumnsOf(usingColumns.predicates) == "b.id a.id b.x a.x");
	CHECK(CountJoined(usingColumns) == 4);

	const QueryShape outer = Parse("SELECT * FROM a LEFT OUTER JOIN b ON a.id = b.id, c");
	CHECK(TablesOf(outer) == "a b c");
	CHECK_FALSE(outer.isPartial);

	// A derived table is skipped, the others are read
	const QueryShape derived = Parse("SELECT * FROM (SELECT id FROM t) d JOIN u ON d.id = u.id");
	CHECK(derived.isPartial);
	CHECK(derived.hasSubquery);
	CHECK(TablesOf(derived) == "u");

	const QueryShape hint = Parse("SELECT * FROM t USE INDEX FOR ORDER BY (idx_a) WHERE a = 1");
	CHECK(hint.hasIndexHint);
	CHECK(TablesOf(hint) == "t");
	CHECK(ColumnsOf(hint.predicates) == "a");
	CHECK_FALSE(hint.hasOrderBy);

	// LEFT is a function here
	const QueryShape left = Parse("SELECT * FROM a JOIN b ON LEFT(a.x, 3) = 'ab'");
	CHECK(TablesOf(left) == "a b");
	REQUIRE(ColumnsOf(left.predicates) == "a.x");
	CHECK(left.predicates[0].isWrapped);
	CHECK(left.predicates[0].isFromJoin);

	const QueryShape none = Parse("SELECT 1");
	CHECK(none.tables.empty());
	CHECK(none.predicates.empty());
}

TEST_CASE("Query shape: the select list, LIMIT, ORDER BY and GROUP BY")
{
	const std::pair<const char*, bool> stars[] = {
		{ "SELECT * FROM t", true }, { "SELECT DISTINCT * FROM t", true }, { "SELECT t.* FROM t", true },
		{ "SELECT a, b.* FROM t b", true }, { "SELECT COUNT(*) FROM t", false }, { "SELECT 2*3", false },
		{ "SELECT a, b FROM t", false },
	};
	for (const auto& [sql, expected] : stars) {
		CAPTURE(sql);
		CHECK(Parse(sql).selectsStar == expected);
	}

	struct LimitCase {
		const char* sql;
		bool hasLimit;
		std::optional<int64_t> offset;
	};
	const LimitCase limits[] = {
		{ "SELECT * FROM t LIMIT 20, 10", true, 20 }, { "SELECT * FROM t LIMIT 10 OFFSET 30", true, 30 },
		{ "SELECT * FROM t LIMIT 10", true, std::nullopt }, { "SELECT * FROM t LIMIT ?, ?", true, std::nullopt },
		{ "SELECT * FROM t", false, std::nullopt }, { "SELECT * FROM (SELECT * FROM t LIMIT 5) x", false, std::nullopt },
	};
	for (const LimitCase& limit : limits) {
		CAPTURE(limit.sql);
		CHECK(Parse(limit.sql).hasLimit == limit.hasLimit);
		CHECK(Parse(limit.sql).offset == limit.offset);
	}

	const QueryShape order = Parse("SELECT * FROM t ORDER BY a, t.b DESC, 3, LOWER(c)");
	CHECK(order.hasOrderBy);
	REQUIRE(order.orderBy.size() == 2);
	CHECK(order.orderBy[0].column.Text() == "a");
	CHECK_FALSE(order.orderBy[0].isDescending);
	CHECK(order.orderBy[1].column.Text() == "t.b");
	CHECK(order.orderBy[1].isDescending);
	CHECK_FALSE(order.isOrderedByRand);

	const QueryShape random = Parse("SELECT * FROM t ORDER BY RAND() LIMIT 1");
	CHECK(random.isOrderedByRand);
	CHECK(random.orderBy.empty());

	CHECK(Parse("SELECT a, COUNT(*) FROM t GROUP BY a").hasGroupBy);
	CHECK_FALSE(Parse("SELECT a FROM t").hasGroupBy);
}

TEST_CASE("Query shape: UNION")
{
	const QueryShape distinct = Parse("SELECT a FROM t UNION SELECT a FROM u WHERE b = 1");
	CHECK(distinct.hasUnion);
	CHECK(distinct.isUnionDistinct);
	CHECK(distinct.isPartial);
	CHECK(distinct.tables.empty());
	CHECK(distinct.predicates.empty());

	const QueryShape all = Parse("SELECT a FROM t UNION ALL SELECT a FROM u");
	CHECK(all.hasUnion);
	CHECK_FALSE(all.isUnionDistinct);
}

TEST_CASE("Query shape: UPDATE and DELETE")
{
	const QueryShape update = Parse("UPDATE t x SET a = 1, b = 2 WHERE x.id = 5 LIMIT 3");
	REQUIRE(TablesOf(update) == "t");
	CHECK(update.tables[0].alias == "x");
	CHECK(update.hasWhere);
	CHECK(update.hasLimit);
	CHECK(ColumnsOf(update.predicates) == "x.id");

	const QueryShape joined = Parse("UPDATE a JOIN b ON a.id = b.a_id SET a.x = 1 WHERE b.y = 2");
	CHECK(TablesOf(joined) == "a b");
	CHECK(joined.predicates.size() == 3);

	const QueryShape everything = Parse("UPDATE t SET a = 1");
	CHECK_FALSE(everything.hasWhere);
	CHECK(everything.predicates.empty());

	for (const char* sql : { "DELETE FROM t WHERE id = 5", "DELETE FROM t AS x WHERE x.id = 5",
			"DELETE QUICK FROM t WHERE id = 5" }) {
		CAPTURE(sql);
		CHECK(TablesOf(Parse(sql)) == "t");
		CHECK(Parse(sql).hasWhere);
	}
	for (const char* sql : { "DELETE a FROM a JOIN b ON a.id = b.a_id WHERE b.y = 2",
			"DELETE FROM a USING a JOIN b ON a.id = b.a_id WHERE b.y = 2" }) {
		CAPTURE(sql);
		CHECK(TablesOf(Parse(sql)) == "a b");
		CHECK(Parse(sql).predicates.size() == 3);
	}

	const QueryShape limited = Parse("DELETE FROM t ORDER BY a LIMIT 5");
	CHECK_FALSE(limited.hasWhere);
	CHECK(limited.hasOrderBy);
	CHECK(limited.hasLimit);
}

TEST_CASE("Query shape: text that is cut off or odd never crashes")
{
	const std::string sql = "SELECT a, b.* FROM t x JOIN (SELECT 1) y ON (x.a = y.b OR LEFT(x.c, 2) = 'q') USE INDEX (i) "
		"WHERE NOT (a BETWEEN 1 AND 2) AND b IN (1, 2) AND c LIKE CONCAT('%', ?) AND d = CASE WHEN e THEN 1 END "
		"AND f > NOW() - INTERVAL -1 DAY ORDER BY a DESC, RAND() LIMIT 1 OFFSET 2";
	for (size_t length = 0; length <= sql.size(); length++) {
		QueryShape::Parse(sql.substr(0, length));
		QueryShape::Parse("SELECT " + sql.substr(length));
		QueryShape::Parse("DELETE " + sql.substr(length));
	}
	QueryShape::Parse("SELECT ) FROM ) WHERE ) = ( END END OR");
}
