#include "core/store/JsonFile.h"

#include <fstream>
#include <system_error>

#include "core/text/Ascii.h"

namespace spyhop::JsonFile {

std::optional<nlohmann::json>
Read(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	if (!file)
		return std::nullopt;

	// No exceptions: a damaged file gives a "discarded" value
	nlohmann::json content = nlohmann::json::parse(file, nullptr, false);
	if (content.is_discarded())
		return std::nullopt;
	return content;
}


bool
Write(const std::filesystem::path& path, const nlohmann::json& content, bool indented)
{
	// Bytes that are not valid UTF-8 are replaced; the library would otherwise refuse to write the whole file
	return WriteText(path, content.dump(indented ? 2 : -1, ' ', false, nlohmann::json::error_handler_t::replace));
}


bool
WriteText(const std::filesystem::path& path, std::string_view text)
{
	std::error_code error;
	std::filesystem::create_directories(path.parent_path(), error);

	std::filesystem::path temporaryPath = path;
	temporaryPath += ".tmp";
	{
		std::ofstream file(temporaryPath, std::ios::binary | std::ios::trunc);
		file << text;
		file.close();
		if (!file) {
			std::filesystem::remove(temporaryPath, error);
			return false;
		}
	}

	std::filesystem::rename(temporaryPath, path, error);
	if (!error)
		return true;
	std::error_code ignored;
	std::filesystem::remove(temporaryPath, ignored);
	return false;
}


std::string
NameForId(std::string_view id)
{
	std::string name;
	for (const char character : id) {
		if (Ascii::IsLetter(character) || Ascii::IsDigit(character))
			name += character;
	}
	return name + ".json";
}

} // namespace spyhop::JsonFile
