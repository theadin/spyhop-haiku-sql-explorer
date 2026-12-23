// Tests of the tips, ported from QueryTipAdvisorTests.cs of the C# version. The tables and plans are made up.
#include <doctest/doctest.h>

#include <algorithm>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/tips/QueryTipAdvisor.h"

using namespace spyhop;
using Rule = QueryTip::Rule;
using Severity = QueryTip::Severity;
using Tips = std::vector<QueryTip>;

namespace {

IndexDetail
Index(const std::string& name, const std::vector<std::string>& columns)
{
	IndexDetail index{ name, name == "PRIMARY", "BTREE", {} };
	for (const std::string& column : columns)
		index.parts.push_back({ column });
	return index;
}


// About 500,000 rows, with an index on customer_id
TableTuningInfo
Orders(const std::vector<IndexDetail>& moreIndexes = {})
{
	TableTuningInfo info{ "shop", "orders", false, 500000, "Dynamic", {}, {} };
	info.columns = { { "id", "bigint unsigned", true }, { "customer_id", "int" }, { "status", "varchar(20)" },
		{ "created_at", "datetime" }, { "flag", "tinyint(1)" }, { "code", "varchar(30)" }, { "notes", "text" },
		{ "payload", "json" } };
	info.indexes = { Index("PRIMARY", { "id" }), Index("idx_cust", { "customer_id" }) };
	info.indexes.insert(info.indexes.end(), moreIndexes.begin(), moreIndexes.end());
	return info;
}


std::optional<TableTuningInfo>
Lookup(const std::string& schema, const std::string& table)
{
	const std::vector<IndexDetail> primary = { Index("PRIMARY", { "id" }) };
	if (table == "orders")
		return Orders();
	if (table == "customers") {
		return TableTuningInfo{ schema, table, false, 100000, "Dynamic",
			{ { "id", "int", true }, { "name", "varchar(100)" }, { "created_at", "datetime" } }, primary };
	}
	if (table == "tiny") {
		return TableTuningInfo{ schema, table, false, 200, "Dynamic", { { "id", "int", true }, { "name", "varchar(20)" } },
			primary };
	}
	if (table == "v")
		return TableTuningInfo{ schema, table, true, std::nullopt, std::nullopt, { { "a", "int" } }, {} };
	return std::nullopt;
}


// A row of a plan
struct Row {
	std::string table;
	std::string type;
	int64_t rows = 500000;
	std::string extra = "";
	std::optional<std::string> key = std::nullopt;
	std::optional<std::string> possibleKeys = std::nullopt;
	std::string selectType = "SIMPLE";
};


ExplainPlan
Plan(const std::vector<Row>& rows)
{
	std::vector<ExplainRow> plan;
	for (const Row& row : rows)
		plan.push_back({ row.selectType, row.table, row.type, row.possibleKeys, row.key, row.rows, row.extra });
	return { plan, "" };
}


Tips
Analyze(const std::string& sql, const std::vector<Row>& plan = {}, const std::vector<IndexDetail>& orderIndexes = {})
{
	return QueryTipAdvisor::Analyze(sql, "shop",
		[&](const std::string& schema, const std::string& table) {
			return table == "orders" ? Orders(orderIndexes) : Lookup(schema, table);
		},
		[&](const std::string&) { return Plan(plan); });
}


bool
Has(const Tips& tips, Rule rule)
{
	return std::any_of(tips.begin(), tips.end(), [&](const QueryTip& tip) { return tip.rule == rule; });
}


QueryTip
Get(const Tips& tips, Rule rule)
{
	REQUIRE(std::count_if(tips.begin(), tips.end(), [&](const QueryTip& tip) { return tip.rule == rule; }) == 1);
	return *std::find_if(tips.begin(), tips.end(), [&](const QueryTip& tip) { return tip.rule == rule; });
}


bool
Contains(const std::string& text, const std::string& part)
{
	return text.find(part) != std::string::npos;
}


std::string
IndexSql(const Tips& tips)
{
	return Get(tips, Rule::MissingIndex).suggestedSql.value_or("");
}

} // namespace


TEST_CASE("Tips: other statements get none, and the server is not asked")
{
	for (const char* sql : { "INSERT INTO orders VALUES (1)", "WITH x AS (SELECT 1) SELECT * FROM x", "SELECT 1; SELECT 2",
			"SELECT /*! 1 */ 1" }) {
		CAPTURE(sql);
		int callCount = 0;
		const Tips tips = QueryTipAdvisor::Analyze(sql, "shop",
			[&](const std::string& schema, const std::string& table) {
				callCount++;
				return Lookup(schema, table);
			},
			[&](const std::string&) {
				callCount++;
				return ExplainPlan();
			});
		REQUIRE(tips.size() == 1);
		CHECK(tips[0].rule == Rule::Unsupported);
		CHECK(tips[0].severity == Severity::Info);
		CHECK(callCount == 0);
	}
	CHECK_FALSE(QueryTipAdvisor::CheckSupported("SELECT * FROM t").has_value());
	CHECK_FALSE(QueryTipAdvisor::CheckSupported("UPDATE t SET a = 1 WHERE id = 1;").has_value());
	CHECK_FALSE(QueryTipAdvisor::CheckSupported("DELETE FROM t WHERE id = 1").has_value());
}

TEST_CASE("Tips: the statement is explained without its delimiter")
{
	std::string received;
	QueryTipAdvisor::Analyze("SELECT * FROM orders WHERE id = 5 ; ", "shop", Lookup, [&](const std::string& sql) {
		received = sql;
		return ExplainPlan();
	});
	CHECK(received == "EXPLAIN SELECT * FROM orders WHERE id = 5");
}

TEST_CASE("Tips: a missing index")
{
	const std::string sql = "SELECT * FROM orders WHERE status = 'x'";
	const QueryTip guess = Get(Analyze(sql), Rule::MissingIndex);
	CHECK(guess.severity == Severity::Suggestion);
	CHECK(guess.suggestedSql == "CREATE INDEX `idx_orders_status` ON `shop`.`orders` (`status`);");

	// The plan agrees: one tip, and it is more important
	const Tips confirmed = Analyze(sql, { { "orders", "ALL", 498000 } });
	CHECK(Get(confirmed, Rule::MissingIndex).severity == Severity::Warning);
	CHECK(Contains(Get(confirmed, Rule::MissingIndex).detail, "EXPLAIN confirms"));
	CHECK_FALSE(Has(confirmed, Rule::FullScan));
	CHECK(confirmed[0].severity == Severity::Warning);
	CHECK(Get(Analyze(sql, { { "orders", "ALL", 20000 } }), Rule::MissingIndex).severity == Severity::Suggestion);

	// The plan knows better
	CHECK_FALSE(Has(Analyze(sql, { { "orders", "ref", 40, "", "idx_status", "idx_status" } }), Rule::MissingIndex));
}

TEST_CASE("Tips: columns that an index serves")
{
	CHECK_FALSE(Has(Analyze("SELECT * FROM orders WHERE id = 5 AND status = 'x'"), Rule::MissingIndex));
	CHECK_FALSE(Has(Analyze("SELECT * FROM orders WHERE customer_id = 5"), Rule::MissingIndex));

	// The primary key is behind the columns of every index
	CHECK_FALSE(Has(Analyze("SELECT * FROM orders WHERE customer_id = 5 AND id > 100"), Rule::MissingIndex));

	// The index has the column, but not in front
	const std::vector<IndexDetail> both = { Index("idx_cs", { "customer_id", "status" }) };
	const QueryTip buried = Get(Analyze("SELECT * FROM orders WHERE status = 'x'", {}, both), Rule::MissingIndex);
	CHECK(Contains(buried.detail, "idx_cs"));
	CHECK(Contains(buried.detail, "first column"));

	const QueryTip partly = Get(Analyze("SELECT * FROM orders WHERE customer_id = 5 AND status = 'x' AND created_at = "
		"'2026-01-01'", {}, both), Rule::MissingIndex);
	CHECK(Contains(partly.title, "no single index covers"));
	CHECK(Contains(*partly.suggestedSql, "(`customer_id`, `status`, `created_at`)"));
	CHECK(Contains(partly.detail, "unnecessary"));
}

TEST_CASE("Tips: the columns of a suggested index")
{
	CHECK(Contains(IndexSql(Analyze("SELECT * FROM orders WHERE created_at > '2026-01-01' AND status = 'x'")),
		"(`status`, `created_at`)"));
	CHECK(Contains(IndexSql(Analyze("SELECT * FROM orders WHERE status = 'x' ORDER BY created_at LIMIT 10")),
		"(`status`, `created_at`)"));
	CHECK(Contains(IndexSql(Analyze("SELECT * FROM orders WHERE notes = 'x'")), "`notes`(100)"));
	CHECK_FALSE(Get(Analyze("SELECT * FROM orders WHERE payload = '{}'"), Rule::MissingIndex).suggestedSql.has_value());
	CHECK(Contains(Get(Analyze("SELECT * FROM orders WHERE flag = 1"), Rule::MissingIndex).detail, "few distinct values"));
}

TEST_CASE("Tips: a long text in an old row format, and long names")
{
	const std::string longName(70, 'c');
	const auto analyze = [&](const char* rowFormat) {
		return IndexSql(QueryTipAdvisor::Analyze("SELECT * FROM t WHERE " + longName + " = 'x'", "s",
			[&](const std::string&, const std::string&) {
				return TableTuningInfo{ "s", "t", false, 500000, rowFormat, { { longName, "varchar(255)" } }, {} };
			},
			[](const std::string&) { return ExplainPlan(); }));
	};
	CHECK(Contains(analyze("Compact"), "`(191));"));
	CHECK_FALSE(Contains(analyze("Dynamic"), "191"));
	CHECK(Contains(analyze("Dynamic"), "CREATE INDEX `idx_t_" + std::string(58, 'c') + "` ON"));
}

TEST_CASE("Tips: small tables, views and OR get no index")
{
	const Tips tiny = Analyze("SELECT * FROM tiny WHERE name = 'x'");
	CHECK_FALSE(Has(tiny, Rule::MissingIndex));
	CHECK(Has(tiny, Rule::SmallTable));

	const Tips view = Analyze("SELECT * FROM v WHERE a = 1");
	CHECK_FALSE(Has(view, Rule::MissingIndex));
	CHECK_FALSE(Has(view, Rule::SmallTable));

	CHECK_FALSE(Has(Analyze("SELECT * FROM orders WHERE status = 'a' OR status = 'b'"), Rule::MissingIndex));
}

TEST_CASE("Tips: joins")
{
	// The first table is read completely anyway
	const Tips join = Analyze("SELECT * FROM orders o JOIN customers c ON c.name = o.status",
		{ { "o", "ALL", 500000 }, { "c", "ALL", 100000, "Using where; Using join buffer (hash join)" } });
	const QueryTip tip = Get(join, Rule::MissingIndex);
	CHECK(Contains(tip.title, "customers c"));
	CHECK(tip.severity == Severity::Warning);
	CHECK(Contains(tip.detail, "join buffer"));
	CHECK_FALSE(Has(join, Rule::FullScan));

	CHECK(Contains(Get(Analyze("SELECT * FROM orders a JOIN orders b ON a.id = b.status"), Rule::MissingIndex).title,
		"orders b"));

	// Both tables have created_at
	CHECK_FALSE(Has(Analyze("SELECT * FROM orders o JOIN customers c ON o.customer_id = c.id WHERE created_at > "
		"'2026-01-01'"), Rule::MissingIndex));
}

TEST_CASE("Tips: comparisons an index cannot serve")
{
	const std::string function = "SELECT * FROM orders WHERE DATE(created_at) = '2026-01-01'";
	CHECK(Has(Analyze(function), Rule::FunctionOnColumn));
	CHECK_FALSE(Has(Analyze(function), Rule::MissingIndex));
	CHECK_FALSE(Has(Analyze(function, {}, { Index("idx_expr", { "" }) }), Rule::FunctionOnColumn));

	const auto has = [](const char* condition, Rule rule) {
		return Has(Analyze(std::string("SELECT * FROM orders WHERE ") + condition), rule);
	};
	CHECK(has("code = 123", Rule::ImplicitConversion));
	CHECK(has("code IN (1, 2)", Rule::ImplicitConversion));
	CHECK_FALSE(has("code = '123'", Rule::ImplicitConversion));
	CHECK_FALSE(has("id = '5'", Rule::ImplicitConversion));
	CHECK_FALSE(has("flag = 1", Rule::ImplicitConversion));

	CHECK(has("status LIKE '%abc'", Rule::LeadingWildcard));
	CHECK(has("status LIKE '_abc'", Rule::LeadingWildcard));
	CHECK_FALSE(has("status LIKE 'abc%'", Rule::LeadingWildcard));
	CHECK_FALSE(has("status = 'abc'", Rule::LeadingWildcard));

	CHECK(has("status = 'a' OR created_at > '2026-01-01'", Rule::OrAcrossColumns));
	CHECK_FALSE(has("status = 'a' OR status = 'b'", Rule::OrAcrossColumns));
	CHECK(Get(Analyze("SELECT * FROM orders WHERE code = NULL"), Rule::NullComparison).severity == Severity::Warning);
}

TEST_CASE("Tips: offsets, stars, sorting and unions")
{
	CHECK(Get(Analyze("SELECT * FROM orders ORDER BY id LIMIT 100000, 10"), Rule::LargeOffset).severity
		== Severity::Warning);
	CHECK(Get(Analyze("SELECT * FROM orders ORDER BY id LIMIT 15000, 10"), Rule::LargeOffset).severity
		== Severity::Suggestion);
	const Tips ordered = Analyze("SELECT * FROM orders ORDER BY id LIMIT 20, 10");
	CHECK_FALSE(Has(ordered, Rule::LargeOffset));
	CHECK_FALSE(Has(ordered, Rule::OffsetWithoutOrder));
	CHECK(Has(Analyze("SELECT * FROM orders LIMIT 20, 10"), Rule::OffsetWithoutOrder));

	const Tips notIn = Analyze("SELECT * FROM orders WHERE customer_id NOT IN (SELECT id FROM customers)");
	CHECK(Has(notIn, Rule::NotInSubquery));
	CHECK(Has(notIn, Rule::NotAnalysed));
	CHECK(Has(Analyze("SELECT * FROM orders ORDER BY RAND() LIMIT 1"), Rule::OrderByRand));

	// A star matters with large columns or several tables
	CHECK(Has(Analyze("SELECT * FROM orders WHERE id = 1"), Rule::SelectStar));
	CHECK_FALSE(Has(Analyze("SELECT * FROM customers WHERE id = 1"), Rule::SelectStar));
	CHECK(Has(Analyze("SELECT * FROM customers c JOIN tiny t ON t.id = c.id"), Rule::SelectStar));

	CHECK(Has(Analyze("SELECT id FROM orders UNION SELECT id FROM customers"), Rule::UnionAllHint));
	CHECK_FALSE(Has(Analyze("SELECT id FROM orders UNION ALL SELECT id FROM customers"), Rule::UnionAllHint));
}

TEST_CASE("Tips: UPDATE and DELETE")
{
	CHECK(Contains(Get(Analyze("UPDATE orders SET flag = 1 WHERE status = 'x'"), Rule::MissingIndex).detail, "lock"));
	CHECK(Get(Analyze("DELETE FROM orders"), Rule::ChangeWithoutWhere).severity == Severity::Warning);
	CHECK(Contains(Get(Analyze("DELETE FROM orders", { { "orders", "ALL" } }), Rule::ChangeWithoutWhere).detail, "batches"));

	const Tips byKey = Analyze("DELETE FROM orders WHERE id = 5");
	CHECK_FALSE(Has(byKey, Rule::MissingIndex));
	CHECK_FALSE(Has(byKey, Rule::ChangeWithoutWhere));
}

TEST_CASE("Tips: what the plan says")
{
	CHECK(Get(Analyze("SELECT * FROM orders WHERE status LIKE '%x'", { { "orders", "ALL" } }), Rule::FullScan).severity
		== Severity::Warning);
	CHECK(Get(Analyze("SELECT * FROM orders WHERE customer_id > 0",
		{ { "orders", "ALL", 500000, "", std::nullopt, "idx_cust" } }), Rule::IndexNotChosen).suggestedSql
		== "ANALYZE TABLE `shop`.`orders`;");

	// Everything was asked for
	for (const char* sql : { "SELECT * FROM orders LIMIT 10", "SELECT * FROM orders" }) {
		const Tips tips = Analyze(sql, { { "orders", "ALL" } });
		CHECK_FALSE(Has(tips, Rule::FullScan));
		CHECK_FALSE(Has(tips, Rule::IndexNotChosen));
	}

	const std::string sorted = "SELECT * FROM orders WHERE customer_id = 5 ORDER BY created_at LIMIT 10";
	CHECK(Contains(Get(Analyze(sorted, { { "orders", "ref", 200000, "Using filesort", "idx_cust" } }), Rule::Filesort)
		.suggestedSql.value_or(""), "(`customer_id`, `created_at`)"));
	CHECK_FALSE(Has(Analyze(sorted, { { "orders", "ref", 50, "Using filesort", "idx_cust" } }), Rule::Filesort));

	CHECK(Has(Analyze("SELECT status, COUNT(*) FROM orders GROUP BY status",
		{ { "orders", "ALL", 200000, "Using temporary; Using filesort" } }), Rule::TemporaryTable));
	CHECK(Has(Analyze("SELECT * FROM orders WHERE id = 1 AND id = 2", { { "orders", "ALL", 0, "Impossible WHERE" } }),
		Rule::ImpossibleWhere));
	CHECK(Has(Analyze("SELECT * FROM orders o WHERE EXISTS (SELECT 1 FROM customers c WHERE c.id = o.customer_id)",
		{ { "orders", "ALL", 100 }, { "customers", "eq_ref", 1, "", "PRIMARY", std::nullopt, "DEPENDENT SUBQUERY" } }),
		Rule::DependentSubquery));

	const Tips wholeIndex
		= Analyze("SELECT customer_id FROM orders WHERE flag = 1", { { "orders", "index", 500000, "", "idx_cust" } });
	CHECK(Has(wholeIndex, Rule::FullIndexScan));
	CHECK(Has(wholeIndex, Rule::MissingIndex));

	// Temporary results are not tables
	CHECK_FALSE(Has(Analyze("SELECT * FROM orders WHERE id = 5", { { "<derived2>", "ALL" }, { "<union1,2>", "ALL" } }),
		Rule::FullScan));
}

TEST_CASE("Tips: what cannot be looked up is said")
{
	const auto fail = [](const std::string& message) { return std::runtime_error(message); };
	const auto noPlan = [](const std::string&) { return ExplainPlan{ std::nullopt, "Unknown column 'x'" }; };

	const Tips noTables = QueryTipAdvisor::Analyze("SELECT * FROM orders WHERE DATE(created_at) = '2026-01-01'", "shop",
		[&](const std::string&, const std::string&) -> std::optional<TableTuningInfo> { throw fail("no connection"); },
		[](const std::string&) { return Plan({}); });
	CHECK(Contains(Get(noTables, Rule::MetadataFailed).detail, "no connection"));
	CHECK(Has(noTables, Rule::FunctionOnColumn));
	CHECK_FALSE(Has(noTables, Rule::MissingIndex));

	const std::string sql = "SELECT * FROM orders WHERE status = 'x'";
	const Tips refused = QueryTipAdvisor::Analyze(sql, "shop", Lookup, noPlan);
	CHECK(Get(refused, Rule::ExplainFailed).severity == Severity::Info);
	CHECK(Contains(Get(refused, Rule::ExplainFailed).detail, "Unknown column 'x'"));
	CHECK(Has(refused, Rule::MissingIndex));
	CHECK(Contains(Get(QueryTipAdvisor::Analyze(sql, "shop", Lookup,
		[&](const std::string&) -> ExplainPlan { throw fail("connection lost"); }), Rule::ExplainFailed).detail,
		"connection lost"));

	const Tips noSchema = QueryTipAdvisor::Analyze(sql, std::nullopt, Lookup, noPlan);
	CHECK(Has(noSchema, Rule::NotAnalysed));
	CHECK_FALSE(Has(noSchema, Rule::MissingIndex));

	std::string askedSchema;
	QueryTipAdvisor::Analyze("SELECT * FROM `other`.`orders` WHERE status = 'x'", std::nullopt,
		[&](const std::string& schema, const std::string& table) {
			askedSchema = schema;
			return Lookup(schema, table);
		},
		noPlan);
	CHECK(askedSchema == "other");
}

TEST_CASE("Tips: the most important first, and none twice")
{
	const Tips tips = Analyze("SELECT * FROM orders WHERE code = NULL AND status LIKE '%x' AND status LIKE '%y'",
		{ { "orders", "ALL" } });
	std::set<std::pair<Rule, std::string>> known;
	for (size_t i = 0; i < tips.size(); i++) {
		CHECK(known.emplace(tips[i].rule, tips[i].title).second);
		if (i > 0)
			CHECK(tips[i - 1].severity >= tips[i].severity);
	}
	CHECK(tips.size() > 2);
}

TEST_CASE("Tips: the plan is read by column name")
{
	QueryTable mysql({ "id", "select_type", "table", "partitions", "type", "possible_keys", "key", "key_len", "ref", "rows",
		"filtered", "Extra" });
	mysql.AddRow({ "1", "SIMPLE", "orders", std::nullopt, "ALL", "idx_cust", std::nullopt, std::nullopt, std::nullopt,
		"498000", "10.00", "Using where" });
	const ExplainPlan plan = ExplainPlan::FromTable(mysql);
	REQUIRE(plan.rows.has_value());
	REQUIRE(plan.rows->size() == 1);
	const ExplainRow& row = plan.rows->front();
	CHECK(row.table == "orders");
	CHECK(row.type == "ALL");
	CHECK(row.possibleKeys == "idx_cust");
	CHECK_FALSE(row.key.has_value());
	CHECK(row.rows == 498000);
	CHECK(row.extra == "Using where");

	// MariaDB has fewer columns
	QueryTable mariaDb({ "id", "select_type", "table", "type", "possible_keys", "key", "key_len", "ref", "rows", "Extra" });
	mariaDb.AddRow({ "1", "SIMPLE", "orders", "ref", "idx_cust", "idx_cust", "4", "const", "12", std::nullopt });
	CHECK(ExplainPlan::FromTable(mariaDb).rows->front().rows == 12);
	CHECK(ExplainPlan::FromTable(mariaDb).rows->front().extra == "");

	QueryTable tree({ "EXPLAIN" });
	tree.AddRow({ "-> Table scan on orders  (cost=1 rows=1)" });
	CHECK_FALSE(ExplainPlan::FromTable(tree).rows.has_value());
	CHECK_FALSE(ExplainPlan::FromTable(tree).error.empty());
}
