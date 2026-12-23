// Ported from SqlCompletionSourceTests.cs in the C# app, with new tests for the join lists and for other schemas.
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/completion/SqlCompletion.h"
#include "core/text/Utf8.h"

using namespace spyhop;
using Strings = std::vector<std::string>;
using Kind = CompletionResult::Kind;

namespace {

// A source that knows no server: the tests put the schemas into the cache by hand
class NoServer : public SchemaMetadataSource {
public:
	std::vector<SchemaInfo> GetSchemas() override { return { { "shop", {}, {} }, { "Archive", {}, {} } }; }
	std::vector<TableInfo> GetTables(const std::string&) override { return {}; }
	std::vector<TableColumnName> GetAllColumnNames(const std::string&) override { return {}; }
	std::vector<ForeignKeyLink> GetForeignKeyLinks(const std::string&) override { return {}; }
};


// A "shop" schema with two tables as the current schema, and an "Archive" schema with one
struct Fixture {
	NoServer server;
	SchemaCompletionCache cache{ server };
	SqlCompletionSource source{ cache, [] { return std::optional<std::string>("shop"); } };

	Fixture()
	{
		SchemaObjects shop;
		shop.tableNames = { "orders", "customers" };
		shop.columnsByTable = { { "orders", { "id", "customer_id", "total" } }, { "customers", { "id", "name" } } };
		shop.foreignKeys = { { "orders", "fk_customer", { "customer_id" }, "shop", "customers", { "id" } } };
		cache.SetSchema("shop", shop);

		SchemaObjects archive;
		archive.tableNames = { "old orders" };
		archive.columnsByTable = { { "old orders", { "closed_on" } } };
		cache.SetSchema("Archive", archive);
	}

	std::optional<CompletionResult> AtEnd(std::string_view text) { return source.GetCompletions(text, text.size()); }
};


Strings
Texts(const std::vector<CompletionItem>& items)
{
	Strings texts;
	for (const CompletionItem& item : items)
		texts.push_back(item.text);
	return texts;
}


bool
Has(const CompletionResult& result, std::string_view text, std::string_view kind)
{
	return std::any_of(result.items.begin(), result.items.end(),
		[&](const CompletionItem& item) { return item.text == text && item.kind == kind; });
}


bool
HasKind(const CompletionResult& result, std::string_view kind)
{
	return std::any_of(result.items.begin(), result.items.end(),
		[&](const CompletionItem& item) { return item.kind == kind; });
}

} // namespace


// ---- Entries ----

TEST_CASE("Completion item: the kind is shown behind the name and counts for the width")
{
	const CompletionItem item{ "orders", "table" };
	CHECK(item.ShowsKind());
	CHECK(item.Name() == "orders");
	CHECK(item.DisplayLength() == 6 + 5 + 3);

	const CompletionItem condition{ " ON a.x = b.y", "foreign key", 0, "ON a.x = b.y" };
	CHECK_FALSE(condition.ShowsKind());
	CHECK(condition.Name() == "ON a.x = b.y");
	CHECK(condition.DisplayLength() == 12);

	// Characters, not bytes
	CHECK(CompletionItem{ "größe", "table" }.DisplayLength() == 5 + 5 + 3);
}

TEST_CASE("Completion item: tables and columns are recognised by their kind")
{
	const std::pair<const char*, bool> tables[] = {
		{ "table", true },
		{ "table, references orders", true },
		{ "column (orders)", false },
		{ "keyword", false },
	};
	for (const auto& [kind, expected] : tables) {
		CAPTURE(kind);
		CHECK(CompletionItem{ "x", kind }.IsTable() == expected);
	}

	const std::pair<const char*, bool> columns[] = {
		{ "column (orders)", true },
		{ "column", true },
		{ "table", false },
		{ "keyword", false },
	};
	for (const auto& [kind, expected] : columns) {
		CAPTURE(kind);
		CHECK(CompletionItem{ "x", kind }.IsColumn() == expected);
	}
}

TEST_CASE("Word characters are letters, digits, underscore and dollar")
{
	const std::pair<char, bool> cases[] = {
		{ 'a', true },
		{ '7', true },
		{ '_', true },
		{ '$', true },
		{ '.', false },
		{ ' ', false },
		{ '(', false },
	};
	for (const auto& [character, expected] : cases) {
		CAPTURE(character);
		CHECK(Ascii::IsWordCharacter(character) == expected);
	}
}

// ---- After a dot ----

TEST_CASE_FIXTURE(Fixture, "Completion: after an alias or a table and a dot its columns are offered")
{
	const std::string text = "SELECT * FROM orders o WHERE o.";
	const auto alias = AtEnd(text);
	REQUIRE(alias.has_value());
	CHECK(alias->kind == Kind::Qualified);
	CHECK(alias->startOffset == text.size());
	CHECK(Texts(alias->items) == Strings{ "id", "customer_id", "total" });
	CHECK(alias->items[0].kind == "column (orders)");

	const auto table = AtEnd("SELECT customers.");
	REQUIRE(table.has_value());
	CHECK(Texts(table->items) == Strings{ "id", "name" });

	CHECK_FALSE(AtEnd("SELECT nothing.").has_value());
	CHECK_FALSE(AtEnd(".").has_value());
}

TEST_CASE_FIXTURE(Fixture, "Completion: after a schema and a dot its tables are offered")
{
	cache.LoadSchemaNames();

	const auto tables = AtEnd("SELECT * FROM archive.");
	REQUIRE(tables.has_value());
	CHECK(Texts(tables->items) == Strings{ "old orders" });

	const auto columns = AtEnd("SELECT archive.`old orders`.cl");
	REQUIRE(columns.has_value());
	CHECK(Texts(columns->items) == Strings{ "closed_on" });

	const auto alias = AtEnd("SELECT * FROM archive.`old orders` AS a WHERE A.");
	REQUIRE(alias.has_value());
	CHECK(Texts(alias->items) == Strings{ "closed_on" });
}

// ---- The general list ----

TEST_CASE_FIXTURE(Fixture, "Completion: the general list holds keywords and the tables of the current schema")
{
	const auto result = AtEnd("SEL");
	REQUIRE(result.has_value());
	CHECK(result->kind == Kind::General);
	CHECK(result->startOffset == 0);
	CHECK(Has(*result, "SELECT", "keyword"));
	CHECK(Has(*result, "orders", "table"));
}

TEST_CASE_FIXTURE(Fixture, "Completion: right after FROM the tables come first with a higher priority")
{
	const auto result = AtEnd("SELECT * FROM ");
	REQUIRE(result.has_value());
	CHECK(result->items[0].IsTable());
	CHECK(result->items[1].IsTable());
	CHECK(result->items[0].priority == 5);
	CHECK(std::count_if(result->items.begin(), result->items.end(),
		[](const CompletionItem& item) { return item.text == "orders"; }) == 1);
}

TEST_CASE_FIXTURE(Fixture, "Completion: the columns of the tables in the statement are offered")
{
	const auto result = source.GetCompletions("SELECT  FROM orders", 7);
	REQUIRE(result.has_value());
	CHECK(Has(*result, "total", "column (orders)"));

	// customers is not mentioned, so its columns are not offered
	CHECK_FALSE(HasKind(*result, "column (customers)"));

	// A table of another schema, with a name that needs backticks
	const auto other = AtEnd("SELECT * FROM archive.`old orders` WHERE ");
	REQUIRE(other.has_value());
	CHECK(Has(*other, "closed_on", "column (old orders)"));
}

TEST_CASE_FIXTURE(Fixture, "Completion: columns come first after WHERE")
{
	const auto result = AtEnd("SELECT * FROM orders WHERE ");
	REQUIRE(result.has_value());
	for (size_t i = 0; i < 3; i++)
		CHECK(result->items[i].kind == "column (orders)");
	CHECK_FALSE(result->items[3].IsColumn());
	CHECK(Has(*result, "SELECT", "keyword"));
}

TEST_CASE_FIXTURE(Fixture, "Completion: other statements of the script do not count")
{
	const auto result = AtEnd("SELECT * FROM orders;\nSELECT * FROM customers WHERE ");
	REQUIRE(result.has_value());
	CHECK(Has(*result, "name", "column (customers)"));
	CHECK_FALSE(HasKind(*result, "column (orders)"));

	// An alias declared in an earlier statement means nothing in this one
	CHECK_FALSE(AtEnd("SELECT * FROM orders o;\nSELECT o.").has_value());
}

TEST_CASE_FIXTURE(Fixture, "Completion: at the start of a statement keywords come first and columns last")
{
	const auto result = source.GetCompletions("SEL FROM orders", 3);
	REQUIRE(result.has_value());
	CHECK(result->items.front().kind == "keyword");
	CHECK(result->items.back().kind == "column (orders)");
}

// ---- The join lists ----

TEST_CASE_FIXTURE(Fixture, "Completion: ON conditions are offered behind a joined table")
{
	const std::string text = "SELECT * FROM orders o JOIN customers";
	const auto touching = source.GetJoinConditions(text, text.size());
	REQUIRE(touching.has_value());
	CHECK(touching->kind == Kind::JoinCondition);
	REQUIRE(touching->items.size() == 1);
	CHECK(touching->items[0].text == " ON o.customer_id = customers.id");
	CHECK(touching->items[0].Name() == "ON o.customer_id = customers.id");
	CHECK(touching->items[0].kind == "foreign key fk_customer");

	const std::string behindSpace = text + " ";
	CHECK(source.GetJoinConditions(behindSpace, behindSpace.size())->items[0].text == "ON o.customer_id = customers.id");
	CHECK_FALSE(source.GetJoinConditions("SELECT 1", 8).has_value());
}

TEST_CASE_FIXTURE(Fixture, "Completion: tables are offered behind JOIN, related ones first")
{
	const std::string text = "SELECT * FROM customers JOIN ";
	const auto result = source.GetJoinTables(text, text.size());
	REQUIRE(result.has_value());
	CHECK(result->kind == Kind::JoinTable);
	CHECK(Texts(result->items) == Strings{ "orders", "customers" });
	CHECK(result->items[0].kind == "table, references customers");
	CHECK(result->items[0].group == 1);
	CHECK(result->items[1].kind == "table");
	CHECK(result->items[1].group == 3);

	// Tables outside the default schema are written with their schema
	const std::string otherText = "SELECT * FROM archive.`old orders` JOIN ";
	const auto other = source.GetJoinTables(otherText, otherText.size());
	REQUIRE(other.has_value());
	CHECK(Texts(other->items) == Strings{ "orders", "customers" });
	CHECK_FALSE(source.GetJoinTables("SELECT 1 ", 9).has_value());
}

// ---- Loading ----

TEST_CASE_FIXTURE(Fixture, "Completion: schemas that are needed but not loaded are asked for once")
{
	Strings requested;
	NoServer emptyServer;
	SchemaCompletionCache emptyCache(emptyServer);
	emptyCache.SetLoadRequestHandler([&](const std::string& schema) { requested.push_back(schema); });
	emptyCache.LoadSchemaNames();
	SqlCompletionSource emptySource(emptyCache, [] { return std::optional<std::string>("shop"); });

	// The server's own spelling is used, and a name that is no schema costs no query
	const std::string text = "SELECT * FROM ARCHIVE.a, nothere.b WHERE ";
	emptySource.GetCompletions(text, text.size());
	emptySource.GetCompletions(text, text.size());
	CHECK(requested == Strings{ "shop", "Archive" });
}

TEST_CASE("Completion: works without a default schema and with a caret behind the text")
{
	NoServer server;
	SchemaCompletionCache cache(server);
	SqlCompletionSource source(cache, [] { return std::optional<std::string>(); });
	const auto result = source.GetCompletions("SEL", 500);
	REQUIRE(result.has_value());
	CHECK(Has(*result, "SELECT", "keyword"));
}
