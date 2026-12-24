#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/model/ResultSet.h"

namespace spyhop {

// A result tab as it is remembered between sessions
struct SavedResult {
	// The SQL tab it belongs to: its place among the SQL tabs, and its name to be sure
	int tabIndex = 0;
	std::string tabTitle;

	std::string title;
	std::string sql;
	std::optional<std::string> schema;
	bool isKept = false;
	bool isSelected = false;

	// When the rows came from the server, in whole seconds
	std::chrono::system_clock::time_point readTime;

	std::shared_ptr<ResultSet> rows;
};


// Keeps the results of each connection in "results", one file per connection. The values can be any bytes, so the files are
// not JSON. Only the user can read them. Safe to use from several threads.
class ResultsStore {
public:
	// A result with more than this is not remembered
	static constexpr int kMaxRowCount = 100000;
	static constexpr uint64_t kMaxByteCount = 20 * 1024 * 1024;
	static bool CanSave(const ResultSet& rows);

	explicit ResultsStore(const std::filesystem::path& dataDirectory);

	// A missing or damaged file gives nothing
	std::vector<SavedResult> Load(std::string_view connectionId) const;

	// The number of a save, to be taken when the results are collected. A save that comes too late, because it was made on
	// another thread, does not replace what a later one has written.
	uint64_t NextTicket() { return ++fLastTicket; }

	// Without results the file is removed. False when it could not be written.
	bool Save(std::string_view connectionId, const std::vector<SavedResult>& results, uint64_t ticket);

	void Delete(std::string_view connectionId);

	// Removes the files of all other connections, and ends all saves that are still under way. For the end of the app.
	void DeleteExcept(const std::vector<std::string>& connectionIds);

private:
	std::filesystem::path PathFor(std::string_view connectionId) const;

	const std::filesystem::path fDirectory;
	std::atomic<uint64_t> fLastTicket{ 0 };

	// Guards the files and the fields below
	mutable std::mutex fMutex;
	// The last save or delete of each file
	std::map<std::filesystem::path, uint64_t> fTickets;
	uint64_t fMinTicket = 0;
};

} // namespace spyhop
