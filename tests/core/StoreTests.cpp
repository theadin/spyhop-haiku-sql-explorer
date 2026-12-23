// Ported from SettingsServiceTests.cs and SessionStoreTests.cs in the C# app. New here: the connection and history stores.
#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "core/model/ConnectionProfile.h"
#include "core/store/ConnectionStore.h"
#include "core/store/QueryHistoryStore.h"
#include "core/store/SessionStore.h"
#include "core/store/SettingsStore.h"
#include "tests/core/TempFolder.h"

using namespace spyhop;

namespace {

const std::string kId = "0f8fad5b-d9cb-469f-a165-70867728950e";


std::string
ReadText(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
}


void
WriteText(const std::filesystem::path& path, const std::string& text)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary) << text;
}


int
CountFiles(const std::filesystem::path& folder)
{
	return static_cast<int>(std::distance(std::filesystem::directory_iterator(folder), std::filesystem::directory_iterator()));
}


QueryHistoryEntry
HistoryEntry(int number)
{
	return { UtcTime::TimePoint(std::chrono::seconds(1767323045 + number)), "SELECT " + std::to_string(number), "shop",
		true, number };
}

} // namespace


// ---- Connections ----

TEST_CASE("Connection: a new one has its own id")
{
	const ConnectionProfile profile;
	CHECK(profile.id.size() == 36);
	CHECK(profile.id[14] == '4');
	CHECK(profile.id != ConnectionProfile().id);
	CHECK(profile.Summary() == "root@127.0.0.1:3306");

	const ConnectionProfile copy = profile.Duplicate();
	CHECK(copy.id != profile.id);
	CHECK(copy.name == "New Connection (copy)");
}

TEST_CASE("Connection: an SSL mode that is not known never means less protection")
{
	for (const SslMode mode : { SslMode::None, SslMode::Preferred, SslMode::Required, SslMode::VerifyCA, SslMode::VerifyFull })
		CHECK(SslModeFromText(ToText(mode)) == mode);
	CHECK(SslModeFromText("verifyfull") == SslMode::VerifyFull);
	CHECK(SslModeFromText("Disabled") == SslMode::None);
	CHECK(SslModeFromText("Requird") == SslMode::Required);
	CHECK(SslModeFromText("") == SslMode::Required);
}

TEST_CASE("Connection store: saved connections come back exactly, in their order")
{
	const TempFolder folder;
	ConnectionStore store(folder.Path());
	REQUIRE(store.Load().has_value());
	CHECK(store.Load()->empty());

	ConnectionProfile first;
	first.name = "Büro \"Haupt\"";
	first.host = "db.example.com";
	first.port = 3307;
	first.userName = "ada";
	first.storePassword = true;
	first.defaultSchema = "shop";
	first.sslMode = SslMode::VerifyFull;
	first.connectTimeoutSeconds = 5;
	first.useCompression = true;
	const ConnectionProfile second;
	REQUIRE(store.Save({ first, second }));

	const auto loaded = ConnectionStore(folder.Path()).Load();
	REQUIRE(loaded.has_value());
	REQUIRE(loaded->size() == 2);
	const ConnectionProfile& profile = loaded->front();
	CHECK(profile.id == first.id);
	CHECK(profile.name == first.name);
	CHECK(profile.host == first.host);
	CHECK(profile.port == 3307);
	CHECK(profile.userName == "ada");
	CHECK(profile.storePassword);
	CHECK(profile.defaultSchema == "shop");
	CHECK(profile.sslMode == SslMode::VerifyFull);
	CHECK(profile.connectTimeoutSeconds == 5);
	CHECK(profile.useCompression);
	CHECK(loaded->back().id == second.id);
	CHECK_FALSE(loaded->back().defaultSchema.has_value());

	// Only the StorePassword switch is there, never a password
	CHECK(ReadText(folder.Path() / "connections.json").find("EncryptedPassword") == std::string::npos);
}

TEST_CASE("Connection store: missing and damaged fields get the default, but not for SSL")
{
	const TempFolder folder;
	WriteText(folder.Path() / "connections.json",
		R"([{"Id":"a","Name":"Old","Port":"x","SslMode":5}, {"Id":"b","Port":99999}, 7])");
	const auto loaded = ConnectionStore(folder.Path()).Load();
	REQUIRE(loaded.has_value());
	REQUIRE(loaded->size() == 2);
	CHECK(loaded->front().name == "Old");
	CHECK(loaded->front().port == 3306);
	CHECK(loaded->front().sslMode == SslMode::Required);
	CHECK(loaded->back().port == 65535);
	CHECK(loaded->back().sslMode == SslMode::Preferred);
}

TEST_CASE("Connection store: a damaged file is reported and kept")
{
	const TempFolder folder;
	WriteText(folder.Path() / "connections.json", "[{ broken");
	ConnectionStore store(folder.Path());
	CHECK_FALSE(store.Load().has_value());

	REQUIRE(store.Save({ ConnectionProfile() }));
	CHECK(ReadText(folder.Path() / "connections.json.damaged") == "[{ broken");
	REQUIRE(store.Load().has_value());
	CHECK(store.Load()->size() == 1);
}

// ---- Settings ----

TEST_CASE("Settings: defaults, and saved values come back")
{
	const TempFolder folder;
	const SettingsStore store(folder.Path());
	CHECK(store.Load().rowLimit == 1000);
	CHECK(store.Load().editorFontSize == 13);
	CHECK(store.Load().acceptedDisclaimerVersion == 0);

	AppSettings settings;
	settings.rowLimit = 250;
	settings.editorFontSize = 15.5;
	settings.acceptedDisclaimerVersion = 1;
	REQUIRE(store.Save(settings));
	const AppSettings loaded = SettingsStore(folder.Path()).Load();
	CHECK(loaded.rowLimit == 250);
	CHECK(loaded.editorFontSize == 15.5);
	CHECK(loaded.acceptedDisclaimerVersion == 1);
}

TEST_CASE("Settings: a damaged value or file does not cost the other settings")
{
	const TempFolder folder;
	const std::filesystem::path path = folder.Path() / "settings.json";
	const SettingsStore store(folder.Path());

	WriteText(path, R"({ "RowLimit": 77, "EditorFontSize": "big", "Theme": "Dark" })");
	AppSettings settings = store.Load();
	CHECK(settings.rowLimit == 77);
	CHECK(settings.editorFontSize == 13);

	// A setting this version does not know survives a save
	settings.rowLimit = 78;
	REQUIRE(store.Save(settings));
	CHECK(ReadText(path).find("\"Theme\": \"Dark\"") != std::string::npos);
	CHECK(store.Load().rowLimit == 78);

	WriteText(path, R"({ "RowLimit": -5, "EditorFontSize": 1000 })");
	CHECK(store.Load().rowLimit == 0);
	CHECK(store.Load().editorFontSize == 72);

	WriteText(path, "not json");
	CHECK(store.Load().rowLimit == 1000);
	REQUIRE(store.Save(AppSettings()));
}

// ---- SQL tabs ----

TEST_CASE("Session store: saved tabs come back exactly")
{
	const TempFolder folder;
	SessionState state;
	state.selectedTab = 1;
	state.tabs.push_back({ "SQL 1", "SELECT 1;\nSELECT 'ü € 😀';", std::nullopt, "shop", false });
	state.tabs.push_back({ "report.sql", "unsaved edit", "/boot/home/report.sql", std::nullopt, true });
	REQUIRE(SessionStore(folder.Path()).Save(kId, state));

	const SessionState loaded = SessionStore(folder.Path()).Load(kId);
	CHECK(loaded.selectedTab == 1);
	REQUIRE(loaded.tabs.size() == 2);
	CHECK(loaded.tabs[0].title == "SQL 1");
	CHECK(loaded.tabs[0].text == "SELECT 1;\nSELECT 'ü € 😀';");
	CHECK(loaded.tabs[0].schema == "shop");
	CHECK_FALSE(loaded.tabs[0].filePath.has_value());
	CHECK_FALSE(loaded.tabs[0].isModified);
	CHECK(loaded.tabs[1].filePath == "/boot/home/report.sql");
	CHECK_FALSE(loaded.tabs[1].schema.has_value());
	CHECK(loaded.tabs[1].isModified);
}

TEST_CASE("Session store: one session for each connection, replaced and deleted on its own")
{
	const TempFolder folder;
	SessionStore store(folder.Path());
	SessionState state;
	state.tabs.resize(1);
	state.tabs[0].text = "first";
	REQUIRE(store.Save("a-1", state));
	state.tabs[0].text = "second";
	REQUIRE(store.Save("b-2", state));
	state.tabs[0].text = "changed";
	REQUIRE(store.Save("b-2", state));
	REQUIRE(store.Load("a-1").tabs.size() == 1);
	CHECK(store.Load("a-1").tabs[0].text == "first");
	REQUIRE(store.Load("b-2").tabs.size() == 1);
	CHECK(store.Load("b-2").tabs[0].text == "changed");

	store.Delete("b-2");
	CHECK(store.Load("b-2").tabs.empty());
	CHECK(CountFiles(folder.Path() / "sessions") == 1);
}

TEST_CASE("Session store: a missing or damaged file gives an empty session")
{
	const TempFolder folder;
	const SessionStore store(folder.Path());
	CHECK(store.Load(kId).tabs.empty());
	CHECK(store.Load(kId).selectedTab == -1);

	const std::filesystem::path path = folder.Path() / "sessions" / "a.json";
	WriteText(path, "{ this is not json");
	CHECK(store.Load("a").tabs.empty());
	WriteText(path, R"({ "SqlTabs": [ { "Text": "x" }, 5 ], "SelectedTabIndex": 9 })");
	REQUIRE(store.Load("a").tabs.size() == 1);
	CHECK(store.Load("a").tabs[0].text == "x");
	CHECK(store.Load("a").selectedTab == -1);
}

// ---- History ----

TEST_CASE("History store: entries come back newest first")
{
	const TempFolder folder;
	QueryHistoryStore store(folder.Path());
	CHECK(store.Load(kId).empty());

	QueryHistoryEntry entry = HistoryEntry(1);
	entry.sql = "SELECT 1\nFROM `größe`";
	entry.schema = std::nullopt;
	entry.succeeded = false;
	REQUIRE(store.Append(kId, entry));
	REQUIRE(store.Append(kId, HistoryEntry(2)));
	REQUIRE(store.Append(kId, HistoryEntry(3)));

	const std::vector<QueryHistoryEntry> loaded = store.Load(kId);
	REQUIRE(loaded.size() == 3);
	CHECK(loaded[0].sql == "SELECT 3");
	CHECK(loaded[0].schema == "shop");
	CHECK(loaded[0].succeeded);
	CHECK(loaded[0].durationMs == 3);
	CHECK(loaded[2].sql == entry.sql);
	CHECK(loaded[2].time == entry.time);
	CHECK_FALSE(loaded[2].schema.has_value());
	CHECK_FALSE(loaded[2].succeeded);
	CHECK(store.Load(kId, 2).size() == 2);

	store.Clear(kId);
	CHECK(store.Load(kId).empty());
}

TEST_CASE("History store: damaged lines are skipped")
{
	const TempFolder folder;
	QueryHistoryStore store(folder.Path());
	REQUIRE(store.Append("a", HistoryEntry(1)));
	std::ofstream(folder.Path() / "history" / "a.jsonl", std::ios::binary | std::ios::app) << "{ half a line\n[]\n\n";
	REQUIRE(store.Append("a", HistoryEntry(2)));
	CHECK(store.Load("a").size() == 2);
}

TEST_CASE("History store: a large file is cut to its newest entries")
{
	const TempFolder folder;
	QueryHistoryStore store(folder.Path());
	QueryHistoryEntry entry = HistoryEntry(0);
	for (int i = 0; i < 1200; i++) {
		entry.sql = std::to_string(i) + std::string(1000, 'x');
		REQUIRE(store.Append("a", entry));
	}
	const std::vector<QueryHistoryEntry> loaded = store.Load("a", 5000);
	CHECK(loaded.size() == QueryHistoryStore::kLinesKeptAfterTrim);
	CHECK(loaded.front().sql.starts_with("1199x"));
	CHECK(store.Load("a", 5000).size() == QueryHistoryStore::kLinesKeptAfterTrim);
}
