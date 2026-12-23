#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// Reading and writing the user's .sql files
namespace spyhop::TextFile {

// The outcome of reading a file: the text, or why there is none
struct Content {
	std::optional<std::string> text;
	std::string error;
};

// True when the start of a file looks like text: almost every binary file has a zero byte early on, and UTF-8 text has
// none
bool LooksLikeText(std::string_view start);

// Reads a file as UTF-8. A byte order mark at the start is left out. Binary files, and text in UTF-16, are refused.
Content Read(const std::filesystem::path& path);

// Writes the text as it is. The reason when it failed, or empty.
std::optional<std::string> Write(const std::filesystem::path& path, std::string_view text);

} // namespace spyhop::TextFile
