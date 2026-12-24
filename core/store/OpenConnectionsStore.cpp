#include "core/store/OpenConnectionsStore.h"

#include <algorithm>
#include <system_error>

#include "core/store/JsonFile.h"

namespace spyhop {

using JsonFile::ValueOr;
using nlohmann::json;

int
OpenConnections::ToShow(const std::vector<bool>& isOpen, int selected)
{
	if (selected < 0 || selected >= static_cast<int>(isOpen.size()))
		return -1;
	if (isOpen[selected])
		return selected;
	const auto last = std::find(isOpen.rbegin(), isOpen.rend(), true);
	return static_cast<int>(isOpen.rend() - last) - 1;
}


OpenConnectionsStore::OpenConnectionsStore(const std::filesystem::path& dataDirectory)
	:
	fPath(dataDirectory / "open-connections.json")
{
}


OpenConnections
OpenConnectionsStore::Load() const
{
	const json content = JsonFile::Read(fPath).value_or(json::object());
	OpenConnections connections;
	connections.connectionIds = ValueOr(content, "ConnectionIds", std::vector<std::string>());
	connections.selected = ValueOr(content, "SelectedIndex", -1);
	return connections;
}


bool
OpenConnectionsStore::Save(const OpenConnections& connections) const
{
	return JsonFile::Write(fPath, { { "ConnectionIds", connections.connectionIds }, { "SelectedIndex", connections.selected } },
		true);
}


void
OpenConnectionsStore::Clear() const
{
	std::error_code ignored;
	std::filesystem::remove(fPath, ignored);
}

} // namespace spyhop
