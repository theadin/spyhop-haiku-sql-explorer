#pragma once

#include <filesystem>

#include "app/support/PasswordStore.h"
#include "core/store/ConnectionStore.h"
#include "core/store/OpenConnectionsStore.h"
#include "core/store/QueryHistoryStore.h"
#include "core/store/ResultsStore.h"
#include "core/store/SchemaCacheStore.h"
#include "core/store/SessionStore.h"
#include "core/store/SettingsStore.h"
#include "core/store/SnippetLibrary.h"

namespace spyhop {

// The files of the user and what is kept in them. There is one of these for the whole app.
class AppServices {
public:
	static AppServices& Get();

	// ~/config/settings/Spyhop, or the folder in SPYHOP_DATA_DIRECTORY, which the tests use so they never touch the user's
	// own files
	const std::filesystem::path dataDirectory;

	// The connections, the snippets, the settings and the open connections are used on the main window's thread only; the other stores on any thread
	ConnectionStore connections;
	SnippetLibrary snippets;
	SettingsStore settingsStore;
	AppSettings settings;
	OpenConnectionsStore openConnections;

	SessionStore sessions;
	ResultsStore results;
	QueryHistoryStore history;
	SchemaCacheStore schemaCache;
	PasswordStore passwords;

private:
	AppServices();
};

} // namespace spyhop
