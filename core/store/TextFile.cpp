#include "core/store/TextFile.h"

#include <cerrno>
#include <cstring>
#include <fstream>
#include <iterator>

namespace spyhop::TextFile {

namespace {

// How much of the start is looked at to tell text from binary data
constexpr size_t kSampleSize = 8192;

constexpr std::string_view kUtf8Mark = "\xEF\xBB\xBF";

} // namespace


bool
LooksLikeText(std::string_view start)
{
	return start.substr(0, kSampleSize).find('\0') == std::string_view::npos;
}


Content
Read(const std::filesystem::path& path)
{
	std::error_code error;
	if (std::filesystem::is_directory(path, error))
		return { std::nullopt, "This is a folder." };

	errno = 0;
	std::ifstream file(path, std::ios::binary);
	if (!file)
		return { std::nullopt, errno != 0 ? std::strerror(errno) : "The file cannot be opened." };
	std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	if (file.bad())
		return { std::nullopt, "The file cannot be read." };

	// UTF-16 has its own marks, and zero bytes in ordinary text
	if (text.starts_with("\xFF\xFE") || text.starts_with("\xFE\xFF"))
		return { std::nullopt, "The file is in UTF-16. Save it as UTF-8 first." };
	if (!LooksLikeText(text))
		return { std::nullopt, "This is not a text file." };
	if (text.starts_with(kUtf8Mark))
		text.erase(0, kUtf8Mark.size());
	return { std::move(text), "" };
}


std::optional<std::string>
Write(const std::filesystem::path& path, std::string_view text)
{
	// The file is written in place and not replaced, so its Haiku attributes (type, position in Tracker) stay
	errno = 0;
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file.write(text.data(), static_cast<std::streamsize>(text.size()));
	file.close();
	if (file.fail())
		return errno != 0 ? std::strerror(errno) : "The file cannot be written.";
	return std::nullopt;
}

} // namespace spyhop::TextFile
