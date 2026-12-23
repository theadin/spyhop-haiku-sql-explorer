#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

// Reading and writing the app's JSON files. Include this only from .cpp files: the JSON library is slow to compile.
namespace spyhop::JsonFile {

// The content of a file. Empty when the file does not exist, cannot be read or is not valid JSON.
std::optional<nlohmann::json> Read(const std::filesystem::path& path);

// Writes a file by way of a temporary file next to it, so a crash cannot leave half a file. Creates the folder when
// needed. False when it could not be written; the old file is then still there.
bool Write(const std::filesystem::path& path, const nlohmann::json& content, bool indented);

// The same for ready-made text
bool WriteText(const std::filesystem::path& path, std::string_view text);

// A field of an object, or the fallback when it is missing or has another type. One bad value in a file that was edited by
// hand then does not cost the user the rest of the file.
template<typename Value>
Value
ValueOr(const nlohmann::json& object, const char* name, Value fallback)
{
	if (!object.is_object())
		return fallback;
	const auto found = object.find(name);
	if (found == object.end())
		return fallback;
	try {
		return found->get<Value>();
	} catch (const nlohmann::json::exception&) {
		return fallback;
	}
}


// A text field, or empty when it is missing, null or not text
inline std::optional<std::string>
OptionalText(const nlohmann::json& object, const char* name)
{
	if (!object.is_object() || !object.contains(name) || !object[name].is_string())
		return std::nullopt;
	return object[name].get<std::string>();
}


// The text, or null
inline nlohmann::json
ToJson(const std::optional<std::string>& text)
{
	return text ? nlohmann::json(*text) : nlohmann::json(nullptr);
}


// "<id>.json", with everything but letters and digits removed from the id. An id can come from a file that was edited by
// hand, and must never lead to a file in another folder.
std::string NameForId(std::string_view id);

} // namespace spyhop::JsonFile
