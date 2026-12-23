#include "core/store/ConnectionStore.h"

#include <algorithm>
#include <system_error>

#include "core/store/JsonFile.h"

namespace spyhop {

using JsonFile::ValueOr;
using nlohmann::json;

namespace {

// The field names are those of the C# app's file

json
ToJson(const ConnectionProfile& profile)
{
	return {
		{ "Id", profile.id },
		{ "Name", profile.name },
		{ "Host", profile.host },
		{ "Port", profile.port },
		{ "UserName", profile.userName },
		{ "StorePassword", profile.storePassword },
		{ "DefaultSchema", JsonFile::ToJson(profile.defaultSchema) },
		{ "SslMode", ToText(profile.sslMode) },
		{ "ConnectTimeoutSeconds", profile.connectTimeoutSeconds },
		{ "UseCompression", profile.useCompression },
	};
}


ConnectionProfile
ToProfile(const json& entry)
{
	// A field that is missing or damaged keeps the value of a new profile
	ConnectionProfile profile;
	profile.id = ValueOr(entry, "Id", profile.id);
	profile.name = ValueOr(entry, "Name", profile.name);
	profile.host = ValueOr(entry, "Host", profile.host);
	profile.port = std::clamp(ValueOr(entry, "Port", profile.port), 1, 65535);
	profile.userName = ValueOr(entry, "UserName", profile.userName);
	profile.storePassword = ValueOr(entry, "StorePassword", profile.storePassword);
	profile.defaultSchema = JsonFile::OptionalText(entry, "DefaultSchema");
	profile.connectTimeoutSeconds = std::max(1, ValueOr(entry, "ConnectTimeoutSeconds", profile.connectTimeoutSeconds));
	profile.useCompression = ValueOr(entry, "UseCompression", profile.useCompression);

	// Unlike the other fields, a damaged SSL mode does not get the default: that could connect without encryption
	if (entry.contains("SslMode"))
		profile.sslMode = SslModeFromText(ValueOr(entry, "SslMode", std::string()));
	return profile;
}

} // namespace


ConnectionStore::ConnectionStore(const std::filesystem::path& dataDirectory)
	:
	fPath(dataDirectory / "connections.json")
{
}


std::optional<std::vector<ConnectionProfile>>
ConnectionStore::Load()
{
	std::error_code ignored;
	if (!std::filesystem::exists(fPath, ignored))
		return std::vector<ConnectionProfile>();

	const std::optional<json> content = JsonFile::Read(fPath);
	fIsDamaged = !content || !content->is_array();
	if (fIsDamaged)
		return std::nullopt;

	std::vector<ConnectionProfile> profiles;
	for (const json& entry : *content) {
		if (entry.is_object())
			profiles.push_back(ToProfile(entry));
	}
	return profiles;
}


bool
ConnectionStore::Save(const std::vector<ConnectionProfile>& profiles)
{
	// Never write over a file that could not be read: the user may still be able to repair it
	if (fIsDamaged) {
		std::filesystem::path damagedPath = fPath;
		damagedPath += ".damaged";
		std::error_code error;
		std::filesystem::rename(fPath, damagedPath, error);
		if (error)
			return false;
		fIsDamaged = false;
	}

	json content = json::array();
	for (const ConnectionProfile& profile : profiles)
		content.push_back(ToJson(profile));
	return JsonFile::Write(fPath, content, true);
}

} // namespace spyhop
