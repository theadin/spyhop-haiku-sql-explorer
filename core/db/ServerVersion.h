#pragma once

#include <string_view>

namespace spyhop {

// True when a server version text (the result of SELECT VERSION()) belongs to a MariaDB server,
// e.g. "10.11.6-MariaDB". Everything else counts as MySQL. Upper and lower case do not matter.
bool IsMariaDbVersion(std::string_view serverVersion);

} // namespace spyhop
