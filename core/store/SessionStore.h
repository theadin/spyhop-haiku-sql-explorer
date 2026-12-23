#pragma once

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace spyhop {

// One SQL tab as it is remembered between sessions
struct SqlTabState {
	// The tab's name without a "modified" mark
	std::string title;

	// The full text, including changes that were never saved to a file
	std::string text;

	// The .sql file the tab was opened from or saved to
	std::optional<std::string> filePath;

	// The tab's default schema
	std::optional<std::string> schema;

	// True when the text differs from what is in the file
	bool isModified = false;
};


// What is remembered about a connection, so its tabs come back the next time it is opened
struct SessionState {
	std::vector<SqlTabState> tabs;
	// -1 is none
	int selectedTab = -1;
};


// Keeps the open SQL tabs of each connection in "sessions", one file per connection. Safe to use from several threads.
class SessionStore {
public:
	explicit SessionStore(const std::filesystem::path& dataDirectory);

	// A missing or damaged file gives an empty session
	SessionState Load(std::string_view connectionId) const;

	// False when the file could not be written
	bool Save(std::string_view connectionId, const SessionState& state);

	// Forgets the session of a connection (used when the connection is deleted)
	void Delete(std::string_view connectionId);

private:
	std::filesystem::path PathFor(std::string_view connectionId) const;

	std::filesystem::path fDirectory;
	std::mutex fWriteMutex;
};

} // namespace spyhop
