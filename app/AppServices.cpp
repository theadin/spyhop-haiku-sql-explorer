#include "app/AppServices.h"

#include <FindDirectory.h>
#include <Path.h>

#include <cstdlib>

namespace spyhop {

namespace {

std::filesystem::path
FindDataDirectory()
{
	if (const char* directory = std::getenv("SPYHOP_DATA_DIRECTORY"))
		return directory;

	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return "/boot/home/config/settings/Spyhop";
	return std::filesystem::path(path.Path()) / "Spyhop";
}

} // namespace


AppServices&
AppServices::Get()
{
	static AppServices services;
	return services;
}


AppServices::AppServices()
	:
	dataDirectory(FindDataDirectory()),
	connections(dataDirectory),
	snippets(dataDirectory),
	settingsStore(dataDirectory),
	settings(settingsStore.Load()),
	openConnections(dataDirectory),
	sessions(dataDirectory),
	results(dataDirectory),
	history(dataDirectory),
	schemaCache(dataDirectory)
{
}

} // namespace spyhop
