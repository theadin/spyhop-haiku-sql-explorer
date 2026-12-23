// Ported from the suggester tests of JoinSuggestionTests.cs and JoinTableSuggesterTests.cs in the C# app.
#include <doctest/doctest.h>

#include <map>
#include <string>
#include <vector>

#include "core/completion/JoinSuggesters.h"

using namespace spyhop;
using Strings = std::vector<std::string>;
using Schemas = std::map<std::string, SchemaObjects>;

namespace {

const std::optional<std::string> kNoSchema;


SchemaObjects
Schema(Strings tables, std::vector<ForeignKeyLink> links)
{
	SchemaObjects objects;
	objects.tableNames = std::move(tables);
	objects.foreignKeys = std::move(links);
	return objects;
}


SchemaLookup
LookupIn(const Schemas& schemas)
{
	return [&schemas](const std::string& name) -> std::shared_ptr<const SchemaObjects> {
		const auto found = schemas.find(name);
		return found == schemas.end() ? nullptr : std::make_shared<const SchemaObjects>(found->second);
	};
}


// Parses the typed SQL and returns the suggested conditions, with the given schemas "loaded"
Strings
Conditions(const char* sql, const std::optional<std::string>& defaultSchema, const Schemas& schemas)
{
	const auto context = JoinContextParser::Parse(sql);
	REQUIRE(context.has_value());
	Strings conditions;
	for (const auto& suggestion : SuggestJoinConditions(*context, defaultSchema, LookupIn(schemas)))
		conditions.push_back(suggestion.condition);
	return conditions;
}


std::vector<JoinTableSuggestion>
JoinTables(const char* sql, const std::optional<std::string>& defaultSchema, const Schemas& schemas)
{
	const auto earlierTables = JoinContextParser::ParseJoinTarget(sql);
	REQUIRE(earlierTables.has_value());
	return SuggestJoinTables(*earlierTables, defaultSchema, LookupIn(schemas));
}


// The table names with a mark for their relation: "<" references the query, ">" is referenced by it
Strings
Marked(const std::vector<JoinTableSuggestion>& suggestions)
{
	Strings names;
	for (const JoinTableSuggestion& suggestion : suggestions) {
		const char* mark = suggestion.relation == JoinTableRelation::kReferencesEarlierTable ? "<"
			: suggestion.relation == JoinTableRelation::kReferencedByEarlierTable ? ">" : "";
		names.push_back(mark + suggestion.table);
	}
	return names;
}


ForeignKeyLink
Link(const std::string& table, const std::string& referencedTable, const std::string& referencedSchema = "shop")
{
	return { table, "fk_" + table + "_" + referencedTable, { "x" }, referencedSchema, referencedTable, { "id" } };
}


const Schemas kGagaBubu = { { "shop", Schema({}, { { "gaga", "fk_gaga", { "bubu_id" }, "shop", "bubu", { "id" } } }) } };

// A small shop: orders point at customers, order items point at orders and products
const Schemas kShop = { { "shop", Schema({ "audit_log", "customers", "order_items", "orders", "products", "shipments" },
	{ Link("orders", "customers"), Link("order_items", "orders"), Link("order_items", "products"),
		Link("shipments", "orders") }) } };

} // namespace


// ---- Conditions ----

TEST_CASE("Join condition: a foreign key in either direction gives the same condition")
{
	const auto context = JoinContextParser::Parse("SELECT * FROM `gaga` JOIN bubu");
	REQUIRE(context.has_value());
	const auto suggestions = SuggestJoinConditions(*context, "shop", LookupIn(kGagaBubu));
	REQUIRE(suggestions.size() == 1);
	CHECK(suggestions[0].condition == "gaga.bubu_id = bubu.id");
	CHECK(suggestions[0].source == "foreign key fk_gaga");

	CHECK(Conditions("SELECT * FROM bubu JOIN gaga ", "shop", kGagaBubu) == Strings{ "gaga.bubu_id = bubu.id" });
	CHECK(Conditions("SELECT * FROM gaga g JOIN bubu AS b ", "shop", kGagaBubu) == Strings{ "g.bubu_id = b.id" });
}

TEST_CASE("Join condition: composite keys, several keys and self joins")
{
	const Schemas composite = { { "shop",
		Schema({}, { { "line", "fk_line", { "order_id", "shop_id" }, "shop", "orders", { "id", "shop_id" } } }) } };
	CHECK(Conditions("SELECT * FROM line JOIN orders ", "shop", composite)
		== Strings{ "line.order_id = orders.id AND line.shop_id = orders.shop_id" });

	const Schemas several = { { "shop", Schema({}, { { "ticket", "fk_created", { "created_by" }, "shop", "users", { "id" } },
		{ "ticket", "fk_assigned", { "assigned_to" }, "shop", "users", { "id" } } }) } };
	CHECK(Conditions("SELECT * FROM ticket t JOIN users u ", "shop", several)
		== Strings{ "t.created_by = u.id", "t.assigned_to = u.id" });

	const Schemas self = { { "shop",
		Schema({}, { { "employees", "fk_manager", { "manager_id" }, "shop", "employees", { "id" } } }) } };
	CHECK(Conditions("SELECT * FROM employees e JOIN employees m ", "shop", self)
		== Strings{ "e.manager_id = m.id", "m.manager_id = e.id" });
}

TEST_CASE("Join condition: the table closest to the join comes first")
{
	const Schemas schemas = { { "shop", Schema({}, { { "c", "fk_a", { "a_id" }, "shop", "a", { "id" } },
		{ "c", "fk_b", { "b_id" }, "shop", "b", { "id" } } }) } };
	CHECK(Conditions("SELECT * FROM a JOIN b ON 1 = 1 JOIN c ", "shop", schemas)
		== Strings{ "c.b_id = b.id", "c.a_id = a.id" });
}

TEST_CASE("Join condition: other schemas and names that need quoting")
{
	const Schemas other = { { "shop", Schema({}, { { "gaga", "fk_gaga", { "bubu_id" }, "other", "bubu", { "id" } } }) },
		{ "other", {} } };
	CHECK(Conditions("SELECT * FROM shop.gaga JOIN other.bubu ", kNoSchema, other) == Strings{ "gaga.bubu_id = bubu.id" });

	const Schemas quoted = { { "shop", Schema({}, { { "my line", "fk", { "order" }, "shop", "my orders", { "id" } } }) } };
	CHECK(Conditions("SELECT * FROM `my line` JOIN `my orders` ", "shop", quoted)
		== Strings{ "`my line`.`order` = `my orders`.id" });
}

TEST_CASE("Join condition: nothing without a foreign key, a loaded schema or a schema name")
{
	CHECK(Conditions("SELECT * FROM gaga JOIN other ", "shop", kGagaBubu).empty());
	CHECK(Conditions("SELECT * FROM gaga JOIN bubu ", "shop", {}).empty());
	CHECK(Conditions("SELECT * FROM gaga JOIN bubu ", kNoSchema, kGagaBubu).empty());
}

// ---- Tables ----

TEST_CASE("Join tables: tables pointing at the table, then tables it points at, then all others")
{
	const auto suggestions = JoinTables("SELECT * FROM orders JOIN ", "shop", kShop);
	CHECK(Marked(suggestions) == Strings{ "<order_items", "<shipments", ">customers", "audit_log", "orders", "products" });
	CHECK(suggestions[0].relatedTable == "orders");
	CHECK(suggestions[2].relatedTable == "orders");
	CHECK(suggestions[3].relatedTable == "");
}

TEST_CASE("Join tables: an alias and different letter case still find the table")
{
	CHECK(Marked(JoinTables("SELECT * FROM orders o JOIN ", "shop", kShop))[0] == "<order_items");
	CHECK(Marked(JoinTables("SELECT * FROM ORDERS JOIN ", "shop", kShop))[0] == "<order_items");
}

TEST_CASE("Join tables: without any foreign key the schema's order is kept")
{
	CHECK(Marked(JoinTables("SELECT * FROM b JOIN ", "shop", { { "shop", Schema({ "a", "b", "c" }, {}) } }))
		== Strings{ "a", "b", "c" });
}

TEST_CASE("Join tables: in a chain the closest table ranks first and tables of the query move down")
{
	// customers and orders point at each other, but both are in the query already
	CHECK(Marked(JoinTables("SELECT * FROM customers c JOIN orders o ON o.customer_id = c.id JOIN ", "shop", kShop))
		== Strings{ "<order_items", "<shipments", "audit_log", "customers", "orders", "products" });
}

TEST_CASE("Join tables: a table that points at itself comes first")
{
	const Schemas schemas = { { "shop", Schema({ "departments", "employees" },
		{ Link("employees", "employees"), Link("employees", "departments") }) } };
	CHECK(Marked(JoinTables("SELECT * FROM employees e JOIN ", "shop", schemas)) == Strings{ "<employees", ">departments" });
}

TEST_CASE("Join tables: a table in another schema is offered with its schema")
{
	const Schemas schemas = { { "shop", Schema({ "orders", "products" }, { Link("orders", "currencies", "other") }) } };
	const auto suggestions = JoinTables("SELECT * FROM orders JOIN ", "shop", schemas);
	REQUIRE(Marked(suggestions) == Strings{ ">currencies", "orders", "products" });
	CHECK(suggestions[0].schema == "other");
	CHECK(suggestions[1].schema == "shop");
}

TEST_CASE("Join tables: without a default schema there is no group of other tables")
{
	CHECK(Marked(JoinTables("SELECT * FROM shop.orders JOIN ", kNoSchema, kShop))
		== Strings{ "<order_items", "<shipments", ">customers" });
}

TEST_CASE("Join tables: nothing when the table in front is not a known table")
{
	CHECK(JoinTables("SELECT * FROM mystery JOIN ", "shop", kShop).empty());
	CHECK(JoinTables("SELECT * FROM orders JOIN ", "shop", {}).empty());
	CHECK(JoinTables("SELECT * FROM orders JOIN ", kNoSchema, kShop).empty());
	CHECK(JoinTables("SELECT * FROM (SELECT 1) x JOIN ", "shop", kShop).empty());
}
