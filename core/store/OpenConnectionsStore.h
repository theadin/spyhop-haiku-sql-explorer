#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace spyhop {

// The connections that were open, so they can be opened again when the app starts the next time
struct OpenConnections {
	// In the order of their tabs. An id is there twice when the connection was open in two tabs.
	std::vector<std::string> connectionIds;
	// -1 when the Home tab was shown
	int selected = -1;

	bool operator==(const OpenConnections&) const = default;

	// Which of them to show after they were opened again: the one that was shown, or the last one that is open when that one
	// could not be opened. -1 is the Home tab.
	static int ToShow(const std::vector<bool>& isOpen, int selected);
};


// Keeps them in open-connections.json
class OpenConnectionsStore {
public:
	explicit OpenConnectionsStore(const std::filesystem::path& dataDirectory);

	// A missing or damaged file gives an empty list
	OpenConnections Load() const;

	// False when the file could not be written
	bool Save(const OpenConnections& connections) const;
	void Clear() const;

private:
	const std::filesystem::path fPath;
};

} // namespace spyhop
