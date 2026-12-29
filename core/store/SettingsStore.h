#pragma once

#include <filesystem>

namespace spyhop {

// Preferences that apply to every connection
struct AppSettings {
	// Most rows that are read per result set; 0 is no limit. A statement with its own LIMIT ignores it.
	int rowLimit = 1000;

	double editorFontSize = 13;

	// How often the server status and the client connections are read again, unless another rate is chosen on the page
	int refreshSeconds = 2;

	// New SQL tabs start with auto-commit off: changes wait for Commit or Roll back. Each tab can switch its own mode.
	bool startTabsInManualCommit = false;

	// Version of the usage disclaimer the user accepted; 0 is never
	int acceptedDisclaimerVersion = 0;

	// Open the connections again that were open when the app was closed, and show their results again. The second one only counts
	// together with the first one.
	bool reopenConnections = false;
	bool reopenResults = false;
};


// Keeps the preferences in settings.json
class SettingsStore {
public:
	explicit SettingsStore(const std::filesystem::path& dataDirectory);

	// A missing or damaged file, or a damaged value, gives the default
	AppSettings Load() const;

	// False when the file could not be written. Settings in the file that this version does not know are kept.
	bool Save(const AppSettings& settings) const;

private:
	std::filesystem::path fPath;
};

} // namespace spyhop
