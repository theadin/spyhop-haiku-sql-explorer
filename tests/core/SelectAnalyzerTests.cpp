#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "core/sql/SelectAnalyzer.h"

using namespace spyhop;

namespace {

// "schema.table: kind,kind,…", or "read-only: reason"
std::string
Describe(const std::string& sql)
{
	const SelectAnalysis analysis = SelectAnalyzer::Analyze(sql);
	if (!analysis.IsEditable())
		return "read-only: " + *analysis.readOnlyReason;
	std::string text = (analysis.schema ? *analysis.schema + "." : "") + analysis.table + ": ";
	for (size_t i = 0; i < analysis.items.size(); i++) {
		const SelectItem& item = analysis.items[i];
		text += i > 0 ? "," : "";
		text += item.kind == SelectItem::Kind::Column ? "col:" + item.columnName
			: item.kind == SelectItem::Kind::Star ? "star" : "expr";
	}
	return text;
}


void
CheckReadOnly(const std::vector<std::string>& statements, const std::string& expected)
{
	for (const std::string& sql : statements) {
		CAPTURE(sql);
		const std::string text = Describe(sql);
		CHECK(text.starts_with("read-only: "));
		CHECK(text.find(expected) != std::string::npos);
	}
}

} // namespace


TEST_CASE("Select analyzer: tables, aliases and names")
{
	CHECK(Describe("SELECT * FROM customers") == "customers: star");
	CHECK(Describe("SELECT id, name FROM shop.customers") == "shop.customers: col:id,col:name");
	CHECK(Describe("SELECT c.id, c.name FROM customers c") == "customers: col:id,col:name");
	CHECK(Describe("SELECT c.id, c.name FROM `customers` AS `c` WHERE c.id > 3 ORDER BY c.id LIMIT 10")
		== "customers: col:id,col:name");
	CHECK(Describe("SELECT c.* FROM shop.customers AS c") == "shop.customers: star");
	CHECK(Describe("SELECT id AS ident, name n, c.email AS 'mail' FROM customers c") == "customers: col:id,col:name,col:email");
	CHECK(Describe("SELECT `id`, `na``me` FROM `my db`.`my``table`") == "my db.my`table: col:id,col:na`me");
	CHECK(Describe("SELECT `group`, `join`, `count` FROM `order` WHERE `having` = 1")
		== "order: col:group,col:join,col:count");
	CHECK(Describe("SELECT count, max FROM stats") == "stats: col:count,col:max");
	CHECK(Describe("select id from shop.t where id > 1 order by id limit 5;") == "shop.t: col:id");
	CHECK(Describe("SELECT SQL_NO_CACHE SQL_CALC_FOUND_ROWS id FROM t") == "t: col:id");
	CHECK(Describe("SELECT * FROM t WHERE id = 3 FOR UPDATE") == "t: star");
}


TEST_CASE("Select analyzer: expressions are told apart from columns")
{
	CHECK(Describe("SELECT id, price * 2 AS double_price, UPPER(name), 'x', NULL, CASE WHEN a THEN 1 END, name IS NULL FROM t")
		== "t: col:id,expr,expr,expr,expr,expr,expr");
	CHECK(Describe("SELECT a DIV b, a MOD b, a COLLATE utf8mb4_bin, BINARY a, a LIKE 'x' FROM t")
		== "t: expr,expr,expr,expr,expr");
	CHECK(Describe("SELECT id, EXTRACT(YEAR FROM created_at) AS y, TRIM(BOTH ' ' FROM name) FROM customers")
		== "customers: col:id,expr,expr");
	CHECK(Describe("SELECT id, (SELECT COUNT(*) FROM orders o WHERE o.customer_id = c.id) AS n FROM customers c")
		== "customers: col:id,expr");
}


TEST_CASE("Select analyzer: comments, strings and subqueries in WHERE do not matter")
{
	CHECK(Describe("/* leading */ SELECT id, -- the key\n name # the name\n FROM /* mid */ customers -- JOIN other GROUP BY x\n "
		"/* UNION ALL */") == "customers: col:id,col:name");
	CHECK(Describe("SELECT /*+ MAX_EXECUTION_TIME(1000) */ id FROM t") == "t: col:id");
	CHECK(Describe("SELECT id, 'a JOIN b GROUP BY c' AS s FROM t WHERE note = 'x UNION y HAVING COUNT(*) DISTINCT' AND "
		"other = \"OVER (w)\"") == "t: col:id,expr");
	CHECK(Describe("SELECT id FROM t WHERE a = 'it\\'s JOIN here' AND b = 'it''s GROUP BY here'") == "t: col:id");
	CHECK(Describe("SELECT * FROM customers WHERE id IN (SELECT o.customer_id FROM orders o JOIN items i ON i.order_id = o.id "
		"GROUP BY o.customer_id HAVING COUNT(*) > 2)") == "customers: star");
}


TEST_CASE("Select analyzer: what makes a result read-only")
{
	CheckReadOnly({ "SELECT * FROM a JOIN b ON a.id = b.a_id", "SELECT * FROM a INNER JOIN b USING (id)",
		"SELECT * FROM a LEFT OUTER JOIN b ON a.id = b.id", "SELECT * FROM a CROSS JOIN b", "SELECT * FROM a NATURAL JOIN b",
		"SELECT * FROM a, b WHERE a.id = b.id", "SELECT * FROM a x, b y", "SELECT * FROM a AS x, b",
		"SELECT * FROM a /* just a comment */ JOIN b ON a.id = b.id",
		"SELECT c.name, COUNT(*) FROM customers c JOIN orders o ON o.customer_id = c.id GROUP BY c.name" }, "joins");
	CheckReadOnly({ "SELECT status FROM orders GROUP BY status" }, "GROUP BY");
	CheckReadOnly({ "SELECT id FROM orders HAVING id > 3" }, "HAVING");
	CheckReadOnly({ "SELECT DISTINCT status FROM orders", "SELECT DISTINCTROW status FROM orders",
		"select distinct * from orders" }, "DISTINCT");
	CheckReadOnly({ "SELECT id FROM a UNION SELECT id FROM b", "SELECT id FROM a INTERSECT SELECT id FROM b",
		"SELECT id FROM a EXCEPT SELECT id FROM b" }, "combines");
	CheckReadOnly({ "SELECT COUNT(*) FROM orders", "SELECT count(id) FROM orders", "SELECT id, SUM(total) FROM orders",
		"SELECT COALESCE(SUM(total), 0) FROM orders", "SELECT GROUP_CONCAT(name) FROM customers",
		"SELECT AVG (total) FROM orders", "SELECT id FROM orders ORDER BY MIN(total)" }, "aggregate");
	CheckReadOnly({ "SELECT id, ROW_NUMBER() OVER (ORDER BY id) FROM orders",
		"SELECT id, RANK() OVER w FROM orders WINDOW w AS (ORDER BY total)" }, "window");
	CheckReadOnly({ "SELECT * FROM (SELECT * FROM orders) AS o", "SELECT * FROM (orders)" }, "subquery");
	CheckReadOnly({ "WITH recent AS (SELECT * FROM orders) SELECT * FROM recent" }, "WITH");
	CheckReadOnly({ "SELECT 1", "SELECT NOW(), 5 + 5" }, "no FROM");
	CheckReadOnly({ "SELECT /*!40001 SQL_NO_CACHE */ * FROM t" }, "version-specific");
	CheckReadOnly({ "SELECT * FROM a; SELECT * FROM b;" }, "single");
	CheckReadOnly({ "SELECT 1 FROM DUAL", "UPDATE t SET a = 1", "SHOW TABLES", "EXPLAIN SELECT * FROM t", "CALL do_things()",
		"DESCRIBE t", "(SELECT id FROM a) UNION (SELECT id FROM b)", "", "   -- just a comment" }, "");
}
