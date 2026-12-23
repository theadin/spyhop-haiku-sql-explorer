#pragma once

#include <filesystem>
#include <optional>
#include <vector>

#include "core/model/ConnectionProfile.h"

namespace spyhop {

// Keeps the saved connections in connections.json. Passwords are never written there; the app keeps them in the Haiku
// key store.
class ConnectionStore {
public:
	explicit ConnectionStore(const std::filesystem::path& dataDirectory);

	// The saved connections in their order. There are none when the file does not exist yet. Empty optional when the file
	// is there but cannot be read, so the app can tell the user instead of showing an empty list.
	std::optional<std::vector<ConnectionProfile>> Load();

	// False when the file could not be written. A file that Load could not read is kept as "connections.json.damaged".
	bool Save(const std::vector<ConnectionProfile>& profiles);

private:
	std::filesystem::path fPath;
	bool fIsDamaged = false;
};

} // namespace spyhop
