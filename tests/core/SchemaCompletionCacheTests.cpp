// Ported from SchemaCompletionCacheTests.cs and SchemaCacheStoreTests.cs in the C# app. The C# cache loads and saves in the
// background by itself; here the app's worker does that, so the tests check the requests for it instead.
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/completion/SchemaCompletionCache.h"
#include "core/store/SchemaCacheStore.h"
#include "tests/core/TempFolder.h"

using namespace spyhop;
using Strings = std::vector<std::string>;

namespace {

const std::string kServerKey = "root@localhost:3306";
const std::string kConnectionId = "0f8fad5b-d9cb-469f-a165-70867728950e";


// A server that answers from lists in memory and counts the questions
class FakeSource : public SchemaMetadataSource {
public:
	Strings schemas{ "shop" };
	std::vector<TableInfo> tables{ { "orders", false, "InnoDB", {}, {} }, { "order_totals", true, {}, {}, {} } };
	std::vector<TableColumnName> columns{ { "orders", "id" }, { "orders", "customer_id" } };
	std::vector<ForeignKeyLink> foreignKeys{ { "orders", "fk_customer", { "customer_id" }, "shop", "customers", { "id" } } };

	int schemaQueries = 0;
	int tableQueries = 0;
	int columnQueries = 0;

	// Runs while the columns are being read: the tests look at the half-loaded cache there, or throw
	std::function<void()> duringColumns;
	bool failForeignKeys = false;

	std::vector<SchemaInfo>
	GetSchemas() override
	{
		schemaQueries++;
		std::vector<SchemaInfo> result;
		for (const std::string& name : schemas)
			result.push_back({ name, {}, {} });
		return result;
	}

	std::vector<TableInfo>
	GetTables(const std::string&) override
	{
		tableQueries++;
		return tables;
	}

	std::vector<TableColumnName>
	GetAllColumnNames(const std::string&) override
	{
		columnQueries++;
		if (duringColumns)
			duringColumns();
		return columns;
	}

	std::vector<ForeignKeyLink>
	GetForeignKeyLinks(const std::string&) override
	{
		if (failForeignKeys)
			throw std::runtime_error("no access");
		return foreignKeys;
	}
};


struct Fixture {
	TempFolder folder;
	SchemaCacheStore store{ folder.Path() };
	std::filesystem::path file = folder.Path() / "schemacache" / "0f8fad5bd9cb469fa16570867728950e.json";

	// Loads the names and the "shop" schema and writes the file, like a first session of a connection does
	void
	SaveFirstSession()
	{
		FakeSource source;
		SchemaCompletionCache cache(source, &store, kConnectionId, kServerKey);
		cache.LoadSchemaNames();
		cache.LoadSchema("shop");
		cache.SaveNow();
	}

	void
	WriteFile(const std::string& content)
	{
		std::filesystem::create_directories(file.parent_path());
		std::ofstream(file) << content;
	}
};


bool
HasTable(const SchemaCompletionCache& cache, const std::string& table)
{
	const auto objects = cache.TryGetSchema("shop");
	return objects && std::find(objects->tableNames.begin(), objects->tableNames.end(), table) != objects->tableNames.end();
}


SchemaSnapshot
SampleSnapshot()
{
	SchemaSnapshot snapshot;
	snapshot.serverKey = kServerKey;
	snapshot.schemaNames = { "shop", "mysql" };
	SchemaObjects& shop = snapshot.schemas["shop"];
	shop.tableNames = { "orders", "order_totals" };
	shop.viewNames = { "order_totals" };
	shop.columnsByTable = { { "orders", { "id", "customer_id" } } };
	shop.foreignKeys = { { "orders", "fk_customer", { "customer_id" }, "shop", "customers", { "id" } } };
	return snapshot;
}

} // namespace


// ---- Loading from the server ----

TEST_CASE("Cache: a loaded schema has tables, views, columns and foreign keys, and is asked for once")
{
	FakeSource source;
	SchemaCompletionCache cache(source);
	cache.LoadSchema("shop");
	cache.LoadSchema("shop");

	const auto objects = cache.TryGetSchema("SHOP");
	REQUIRE(objects);
	CHECK(objects->isComplete);
	CHECK(objects->tableNames == Strings{ "orders", "order_totals" });
	CHECK(objects->viewNames.contains("ORDER_TOTALS"));
	CHECK(objects->columnsByTable.at("ORDERS") == Strings{ "id", "customer_id" });
	CHECK(objects->foreignKeys.size() == 1);
	CHECK(source.tableQueries == 1);
	CHECK(source.columnQueries == 1);
}

TEST_CASE("Cache: the table list is available while the columns are still loading")
{
	FakeSource source;
	SchemaCompletionCache cache(source);
	bool wasChecked = false;
	source.duringColumns = [&] {
		const auto early = cache.TryGetSchema("shop");
		REQUIRE(early);
		CHECK_FALSE(early->isComplete);
		CHECK(early->tableNames == Strings{ "orders", "order_totals" });
		CHECK(early->viewNames.contains("order_totals"));
		CHECK(early->columnsByTable.empty());
		wasChecked = true;
	};
	cache.LoadSchema("shop");

	CHECK(wasChecked);
	CHECK(cache.TryGetSchema("shop")->isComplete);
}

TEST_CASE("Cache: a failed columns query leaves nothing cached and the next request tries again")
{
	FakeSource source;
	SchemaCompletionCache cache(source);
	source.duringColumns = [] { throw std::runtime_error("no access"); };
	cache.LoadSchema("shop");
	CHECK_FALSE(cache.TryGetSchema("shop"));

	source.duringColumns = nullptr;
	cache.LoadSchema("shop");
	CHECK(source.columnQueries == 2);
	CHECK(cache.TryGetSchema("shop")->isComplete);
}

TEST_CASE("Cache: a failed foreign key query still gives tables and columns")
{
	FakeSource source;
	source.failForeignKeys = true;
	SchemaCompletionCache cache(source);
	cache.LoadSchema("shop");
	REQUIRE(cache.TryGetSchema("shop"));
	CHECK(cache.TryGetSchema("shop")->foreignKeys.empty());
	CHECK(cache.TryGetSchema("shop")->columnsByTable.size() == 1);
}

TEST_CASE_FIXTURE(Fixture, "Cache: reading the schema names removes schemas that no longer exist")
{
	FakeSource source;
	source.schemas = { "shop", "old" };
	SchemaCompletionCache cache(source, &store, kConnectionId, kServerKey);
	cache.LoadSchemaNames();
	CHECK(cache.SchemaNames() == Strings{ "shop", "old" });
	cache.LoadSchema("shop");
	cache.LoadSchema("old");
	CHECK(cache.TryGetSchema("old"));

	source.schemas = { "shop" };
	cache.LoadSchemaNames();
	CHECK_FALSE(cache.TryGetSchema("old"));
	CHECK(cache.TryGetSchema("shop"));

	// It is gone from the file too
	cache.SaveNow();
	const auto saved = store.Load(kConnectionId, kServerKey);
	REQUIRE(saved);
	CHECK(saved->schemas.size() == 1);
	CHECK(saved->schemas.contains("shop"));

	// An empty answer is not trusted
	source.schemas = {};
	cache.LoadSchemaNames();
	CHECK(cache.TryGetSchema("shop"));
}

// ---- The cache and its file ----

TEST_CASE_FIXTURE(Fixture, "Cache: the file fills everything without asking the server")
{
	SaveFirstSession();
	FakeSource source;
	SchemaCompletionCache cache(source, &store, kConnectionId, kServerKey);
	cache.LoadFromDisk();

	CHECK(cache.SchemaNames() == Strings{ "shop" });
	const auto objects = cache.TryGetSchema("SHOP");
	REQUIRE(objects);
	CHECK(objects->isComplete);
	CHECK(objects->tableNames == Strings{ "orders", "order_totals" });
	CHECK(objects->viewNames.contains("ORDER_TOTALS"));
	CHECK(objects->columnsByTable.at("ORDERS") == Strings{ "id", "customer_id" });
	CHECK(objects->foreignKeys.at(0).constraintName == "fk_customer");
	CHECK(source.schemaQueries + source.tableQueries + source.columnQueries == 0);
}

TEST_CASE_FIXTURE(Fixture, "Cache: names from the file are used until the server's answer replaces them")
{
	SaveFirstSession();

	// Meanwhile somebody added a table
	FakeSource source;
	source.tables.push_back({ "payments", false, "InnoDB", {}, {} });
	SchemaCompletionCache cache(source, &store, kConnectionId, kServerKey);
	cache.LoadFromDisk();
	CHECK_FALSE(HasTable(cache, "payments"));

	// The table list of the new load must not take the columns of the file's data away
	source.duringColumns = [&] {
		CHECK(cache.TryGetSchema("shop")->isComplete);
		CHECK(cache.TryGetSchema("shop")->columnsByTable.at("orders").size() == 2);
	};
	cache.LoadSchema("shop");
	CHECK(source.tableQueries == 1);
	CHECK(HasTable(cache, "payments"));

	// Data from the file never replaces data from the server
	cache.LoadFromDisk();
	CHECK(HasTable(cache, "payments"));

	// The next session sees the new table at once
	cache.SaveNow();
	SchemaCompletionCache third(source, &store, kConnectionId, kServerKey);
	third.LoadFromDisk();
	CHECK(HasTable(third, "payments"));
}

TEST_CASE_FIXTURE(Fixture, "Cache: a failed load keeps the names from the file and the next request tries again")
{
	SaveFirstSession();
	FakeSource source;
	source.duringColumns = [] { throw std::runtime_error("server went away"); };
	SchemaCompletionCache cache(source, &store, kConnectionId, kServerKey);
	cache.LoadFromDisk();
	cache.LoadSchema("shop");
	CHECK(cache.TryGetSchema("shop")->isComplete);
	CHECK(cache.TryGetSchema("shop")->columnsByTable.at("orders").size() == 2);

	source.duringColumns = nullptr;
	cache.LoadSchema("shop");
	CHECK(source.columnQueries == 2);
}

TEST_CASE_FIXTURE(Fixture, "Cache: a half-loaded schema is not written to the file")
{
	FakeSource source;
	SchemaCompletionCache cache(source, &store, kConnectionId, kServerKey);
	cache.LoadSchemaNames();
	source.duringColumns = [&] {
		cache.SaveNow();
		const auto saved = store.Load(kConnectionId, kServerKey);
		REQUIRE(saved);
		CHECK(saved->schemaNames == Strings{ "shop" });
		CHECK(saved->schemas.empty());
	};
	cache.LoadSchema("shop");
	cache.SaveNow();
	CHECK(store.Load(kConnectionId, kServerKey)->schemas.size() == 1);
}

TEST_CASE_FIXTURE(Fixture, "Cache: schemas that were not opened in this session stay in the file")
{
	FakeSource source;
	source.schemas = { "shop", "blog" };
	SchemaCompletionCache first(source, &store, kConnectionId, kServerKey);
	first.LoadSchemaNames();
	first.LoadSchema("shop");
	first.LoadSchema("blog");
	first.SaveNow();

	SchemaCompletionCache second(source, &store, kConnectionId, kServerKey);
	second.LoadFromDisk();
	second.LoadSchemaNames();
	second.LoadSchema("shop");
	second.SaveNow();
	CHECK(store.Load(kConnectionId, kServerKey)->schemas.size() == 2);
}

TEST_CASE_FIXTURE(Fixture, "Cache: a file for another server or a damaged file is not used")
{
	SaveFirstSession();
	FakeSource source;
	SchemaCompletionCache other(source, &store, kConnectionId, "root@otherhost:3306");
	other.LoadFromDisk();
	CHECK(other.SchemaNames().empty());
	CHECK_FALSE(other.TryGetSchema("shop"));

	WriteFile("not json at all");
	SchemaCompletionCache damaged(source, &store, kConnectionId, kServerKey);
	damaged.LoadFromDisk();
	CHECK_FALSE(damaged.TryGetSchema("shop"));
	damaged.LoadSchema("shop");
	CHECK(damaged.TryGetSchema("shop"));
}

TEST_CASE_FIXTURE(Fixture, "Cache: a change is reported, and SaveNow writes only when something changed")
{
	SaveFirstSession();
	FakeSource source;
	int changes = 0;
	SchemaCompletionCache cache(source, &store, kConnectionId, kServerKey);
	cache.SetChangeHandler([&] { changes++; });

	// Reading the file changes nothing, so there is nothing to write back
	cache.LoadFromDisk();
	std::filesystem::remove(file);
	cache.SaveNow();
	CHECK(changes == 0);
	CHECK_FALSE(std::filesystem::exists(file));

	cache.LoadSchema("shop");
	CHECK(changes == 1);
	cache.SaveNow();
	CHECK(std::filesystem::exists(file));
}

TEST_CASE_FIXTURE(Fixture, "Cache: a save that failed is tried again")
{
	// A file where the folder should be makes writing impossible
	const std::filesystem::path blocker = folder.Path() / "schemacache";
	std::ofstream(blocker) << "x";
	FakeSource source;
	SchemaCompletionCache cache(source, &store, kConnectionId, kServerKey);
	cache.LoadSchema("shop");
	cache.SaveNow();
	CHECK_FALSE(store.Load(kConnectionId, kServerKey));

	std::filesystem::remove(blocker);
	cache.SaveNow();
	CHECK(store.Load(kConnectionId, kServerKey));
}

// ---- Requests and refresh ----

TEST_CASE("Cache: a schema is requested once until it was loaded, and again after a failure")
{
	FakeSource source;
	SchemaCompletionCache cache(source);
	Strings requested;
	cache.SetLoadRequestHandler([&](const std::string& schema) { requested.push_back(schema); });

	cache.RequestSchema("shop");
	cache.RequestSchema("SHOP");
	CHECK(requested == Strings{ "shop" });

	// Not while it is loading
	source.duringColumns = [&] {
		cache.RequestSchema("shop");
		throw std::runtime_error("no access");
	};
	cache.LoadSchema("shop");
	CHECK(requested.size() == 1);

	cache.RequestSchema("shop");
	CHECK(requested.size() == 2);
	source.duringColumns = nullptr;
	cache.LoadSchema("shop");
	cache.RequestSchema("shop");
	CHECK(requested.size() == 2);
}

TEST_CASE("Cache: a refresh keeps the old data and requests the new")
{
	FakeSource source;
	SchemaCompletionCache cache(source);
	Strings requested;
	cache.SetLoadRequestHandler([&](const std::string& schema) { requested.push_back(schema); });
	cache.LoadSchemaNames();
	cache.LoadSchema("shop");

	// One schema
	source.tables.push_back({ "payments", false, "InnoDB", {}, {} });
	cache.Refresh("shop");
	CHECK(requested == Strings{ "shop" });
	CHECK(cache.TryGetSchema("shop")->isComplete);
	CHECK_FALSE(HasTable(cache, "payments"));
	cache.LoadSchema("shop");
	CHECK(HasTable(cache, "payments"));

	// Everything
	source.schemas = { "shop", "blog" };
	cache.Refresh();
	CHECK(cache.SchemaNames() == Strings{ "shop", "blog" });
	CHECK(requested == Strings{ "shop", "shop" });

	// A schema that was never cached is not loaded
	cache.Refresh("blog");
	CHECK(requested.size() == 2);
}

TEST_CASE("Cache: a load that was running during a refresh is loaded again by the next request")
{
	FakeSource source;
	SchemaCompletionCache cache(source);
	source.duringColumns = [&] { cache.Refresh("shop"); };
	cache.LoadSchema("shop");

	// The data may be from before the change: it is used, but asked for again
	CHECK(cache.TryGetSchema("shop"));
	source.duringColumns = nullptr;
	cache.LoadSchema("shop");
	CHECK(source.columnQueries == 2);
	cache.LoadSchema("shop");
	CHECK(source.columnQueries == 2);
}

TEST_CASE("Cache: a schema that was set directly is not loaded from the server")
{
	FakeSource source;
	SchemaCompletionCache cache(source);
	SchemaObjects objects;
	objects.tableNames = { "t" };
	cache.SetSchema("demo", objects);
	cache.LoadSchema("demo");
	CHECK(source.tableQueries == 0);
	CHECK(cache.TryGetSchema("demo")->tableNames == Strings{ "t" });
}

// ---- The store ----

TEST_CASE_FIXTURE(Fixture, "Cache store: a snapshot is loaded back with all its names")
{
	REQUIRE(store.Save(kConnectionId, SampleSnapshot()));
	const auto loaded = store.Load(kConnectionId, kServerKey);
	REQUIRE(loaded);
	CHECK(loaded->schemaNames == Strings{ "shop", "mysql" });
	const SchemaObjects& shop = loaded->schemas.at("shop");
	CHECK(shop.tableNames == Strings{ "orders", "order_totals" });
	CHECK(shop.viewNames.size() == 1);
	CHECK(shop.columnsByTable.at("orders") == Strings{ "id", "customer_id" });
	REQUIRE(shop.foreignKeys.size() == 1);
	CHECK(shop.foreignKeys[0].constraintName == "fk_customer");
	CHECK(shop.foreignKeys[0].columns == Strings{ "customer_id" });
	CHECK(shop.foreignKeys[0].referencedSchema == "shop");
	CHECK(shop.foreignKeys[0].referencedTable == "customers");
	CHECK(shop.foreignKeys[0].referencedColumns == Strings{ "id" });

	// Each connection has its own file
	CHECK_FALSE(store.Load("another", kServerKey));
}

TEST_CASE_FIXTURE(Fixture, "Cache store: saving again replaces the file and leaves no temporary file")
{
	store.Save(kConnectionId, SampleSnapshot());
	SchemaSnapshot second = SampleSnapshot();
	second.schemaNames = { "other" };
	store.Save(kConnectionId, second);
	CHECK(store.Load(kConnectionId, kServerKey)->schemaNames == Strings{ "other" });

	size_t fileCount = 0;
	for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(file.parent_path()))
		fileCount++;
	CHECK(fileCount == 1);
}

TEST_CASE_FIXTURE(Fixture, "Cache store: files that must be ignored")
{
	CHECK_FALSE(store.Load(kConnectionId, kServerKey));

	store.Save(kConnectionId, SampleSnapshot());
	CHECK_FALSE(store.Load(kConnectionId, "root@otherhost:3306"));

	SchemaSnapshot newer = SampleSnapshot();
	newer.formatVersion = SchemaCacheStore::kCurrentFormatVersion + 1;
	store.Save(kConnectionId, newer);
	CHECK_FALSE(store.Load(kConnectionId, kServerKey));

	// Damaged, or valid JSON with the wrong content
	for (const char* content : { "{ this is not json", "", "[]", "null", "{}",
			R"({"FormatVersion":1,"ServerKey":"root@localhost:3306","SchemaNames":null,"Schemas":{}})",
			R"({"FormatVersion":1,"ServerKey":"root@localhost:3306","SchemaNames":[],"Schemas":{"shop":5}})" }) {
		CAPTURE(content);
		WriteFile(content);
		CHECK_FALSE(store.Load(kConnectionId, kServerKey));
	}
}

TEST_CASE_FIXTURE(Fixture, "Cache store: names that are not valid UTF-8 do not stop the file from being written")
{
	SchemaSnapshot snapshot = SampleSnapshot();
	snapshot.schemaNames = { "bad\xff" };
	CHECK(store.Save(kConnectionId, snapshot));
	CHECK(store.Load(kConnectionId, kServerKey));
}

TEST_CASE_FIXTURE(Fixture, "Cache store: deleting removes the file, and an id cannot lead out of the folder")
{
	store.Save(kConnectionId, SampleSnapshot());
	CHECK(std::filesystem::exists(file));
	store.Delete(kConnectionId);
	CHECK_FALSE(std::filesystem::exists(file));
	store.Delete(kConnectionId);

	store.Save("../../evil", SampleSnapshot());
	CHECK(std::filesystem::exists(file.parent_path() / "evil.json"));
}

TEST_CASE("Cache store: the server key names user, host and port in lower case")
{
	CHECK(SchemaCacheStore::ServerKeyOf("Root", "DB.Example.com", 3307) == "root@db.example.com:3307");
}
