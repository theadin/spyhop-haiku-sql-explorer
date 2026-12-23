#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/text/UtcTime.h"

namespace spyhop {

// One statement that was run
struct QueryHistoryEntry {
	UtcTime::TimePoint time;
	std::string sql;
	// The default schema at that moment
	std::optional<std::string> schema;
	bool succeeded = false;
	int64_t durationMs = 0;
};


// Keeps the statements that were run on each connection in "history", one file per connection with one line of JSON per
// statement. Safe to use from several threads.
class QueryHistoryStore {
public:
	// A file larger than this is cut to its newest lines when it is read
	static constexpr uintmax_t kTrimSize = 1000000;
	static constexpr size_t kLinesKeptAfterTrim = 1000;

	explicit QueryHistoryStore(const std::filesystem::path& dataDirectory);

	// False when the file could not be written
	bool Append(std::string_view connectionId, const QueryHistoryEntry& entry);

	// The newest entries, newest first. Damaged lines are skipped.
	std::vector<QueryHistoryEntry> Load(std::string_view connectionId, size_t maxEntries = 500);

	void Clear(std::string_view connectionId);

private:
	std::filesystem::path PathFor(std::string_view connectionId) const;

	std::filesystem::path fDirectory;
	std::mutex fMutex;
};

} // namespace spyhop
