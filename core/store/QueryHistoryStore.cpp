#include "core/store/QueryHistoryStore.h"

#include <fstream>
#include <system_error>

#include "core/store/JsonFile.h"

namespace spyhop {

using JsonFile::ValueOr;
using nlohmann::json;

namespace {

std::vector<std::string>
ReadLines(const std::filesystem::path& path)
{
	std::vector<std::string> lines;
	std::ifstream file(path, std::ios::binary);
	for (std::string line; std::getline(file, line);)
		lines.push_back(std::move(line));
	return lines;
}

} // namespace


QueryHistoryStore::QueryHistoryStore(const std::filesystem::path& dataDirectory)
	:
	fDirectory(dataDirectory / "history")
{
}


bool
QueryHistoryStore::Append(std::string_view connectionId, const QueryHistoryEntry& entry)
{
	const json content = {
		{ "TimeUtc", UtcTime::ToText(entry.time) },
		{ "Sql", entry.sql },
		{ "Schema", JsonFile::ToJson(entry.schema) },
		{ "Success", entry.succeeded },
		{ "DurationMs", entry.durationMs },
	};

	// JSON writes a line break inside a text as "\n", so an entry is always one line
	const std::string line = content.dump(-1, ' ', false, json::error_handler_t::replace) + "\n";

	const std::lock_guard lock(fMutex);
	std::error_code ignored;
	std::filesystem::create_directories(fDirectory, ignored);
	std::ofstream file(PathFor(connectionId), std::ios::binary | std::ios::app);
	file << line;
	file.close();
	return !file.fail();
}


std::vector<QueryHistoryEntry>
QueryHistoryStore::Load(std::string_view connectionId, size_t maxEntries)
{
	const std::filesystem::path path = PathFor(connectionId);
	std::vector<std::string> lines;
	{
		const std::lock_guard lock(fMutex);
		lines = ReadLines(path);

		// Keep the file from growing without limit
		std::error_code error;
		const uintmax_t size = std::filesystem::file_size(path, error);
		if (!error && size > kTrimSize && lines.size() > kLinesKeptAfterTrim) {
			lines.erase(lines.begin(), lines.end() - kLinesKeptAfterTrim);
			std::string text;
			for (const std::string& line : lines)
				text += line + "\n";
			JsonFile::WriteText(path, text);
		}
	}

	// Newest first
	std::vector<QueryHistoryEntry> entries;
	for (size_t i = lines.size(); i-- > 0 && entries.size() < maxEntries;) {
		const json content = json::parse(lines[i], nullptr, false);
		const std::optional<UtcTime::TimePoint> time = UtcTime::FromText(ValueOr(content, "TimeUtc", std::string()));
		if (!time)
			continue;
		entries.push_back({ *time, ValueOr(content, "Sql", std::string()), JsonFile::OptionalText(content, "Schema"),
			ValueOr(content, "Success", false), ValueOr<int64_t>(content, "DurationMs", 0) });
	}
	return entries;
}


void
QueryHistoryStore::Clear(std::string_view connectionId)
{
	const std::lock_guard lock(fMutex);
	std::error_code ignored;
	std::filesystem::remove(PathFor(connectionId), ignored);
}


std::filesystem::path
QueryHistoryStore::PathFor(std::string_view connectionId) const
{
	return fDirectory / (JsonFile::NameForId(connectionId) + "l");
}

} // namespace spyhop
