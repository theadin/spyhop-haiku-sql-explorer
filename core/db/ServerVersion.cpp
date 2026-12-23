#include "core/db/ServerVersion.h"

#include <algorithm>

namespace spyhop {

namespace {

// Lower-cases an ASCII letter and leaves every other character alone. Unlike std::tolower, this does not
// depend on the user's locale.
char
ToLowerAscii(char character)
{
	if (character >= 'A' && character <= 'Z')
		return static_cast<char>(character - 'A' + 'a');
	return character;
}

} // namespace


bool
IsMariaDbVersion(std::string_view serverVersion)
{
	constexpr std::string_view kMarker = "mariadb";

	// Search for the marker, comparing without regard to upper and lower case
	const auto found = std::search(serverVersion.begin(), serverVersion.end(), kMarker.begin(), kMarker.end(),
		[](char fromVersion, char fromMarker) { return ToLowerAscii(fromVersion) == fromMarker; });
	return found != serverVersion.end();
}

} // namespace spyhop
