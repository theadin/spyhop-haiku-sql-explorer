#pragma once

#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

#include "core/edit/ResultEdits.h"

// Writes the rows of a result as CSV, JSON or INSERT statements
namespace spyhop::ResultExporter {

enum class Format {
	Csv,		// RFC 4180 with a line of titles; NULL as NULL
	Json,		// an array with one object for each row
	Insert		// INSERT statements with 100 rows each
};

// What to export. It has a copy of the edits, so it can be written on another thread while the user goes on.
struct Job {
	// The values as they are on screen, with the edits that are not applied yet
	ResultEdits values;
	// The numbers of the rows, in the order they are written
	std::vector<int> rows;
	Format format = Format::Csv;
	// For INSERT
	std::string table = {};
};

// Stops early when the stream fails
void Write(std::ostream& stream, const Job& job);

// Replaces the file. The reason when it failed, or empty.
std::optional<std::string> WriteFile(const std::filesystem::path& path, const Job& job);

} // namespace spyhop::ResultExporter
