#include "core/store/SessionStore.h"

#include <system_error>

#include "core/store/JsonFile.h"

namespace spyhop {

using JsonFile::ValueOr;
using nlohmann::json;

SessionStore::SessionStore(const std::filesystem::path& dataDirectory)
	:
	fDirectory(dataDirectory / "sessions")
{
}


SessionState
SessionStore::Load(std::string_view connectionId) const
{
	const json content = JsonFile::Read(PathFor(connectionId)).value_or(json::object());
	SessionState state;
	for (const json& entry : ValueOr(content, "SqlTabs", json::array())) {
		if (!entry.is_object())
			continue;
		SqlTabState tab;
		tab.title = ValueOr(entry, "Title", std::string());
		tab.text = ValueOr(entry, "Text", std::string());
		tab.filePath = JsonFile::OptionalText(entry, "FilePath");
		tab.schema = JsonFile::OptionalText(entry, "Schema");
		tab.isModified = ValueOr(entry, "IsDirty", false);
		state.tabs.push_back(std::move(tab));
	}

	// Only a tab that exists can be selected
	const int selectedTab = ValueOr(content, "SelectedTabIndex", -1);
	if (selectedTab >= 0 && selectedTab < static_cast<int>(state.tabs.size()))
		state.selectedTab = selectedTab;
	return state;
}


bool
SessionStore::Save(std::string_view connectionId, const SessionState& state)
{
	json tabs = json::array();
	for (const SqlTabState& tab : state.tabs) {
		tabs.push_back({
			{ "Title", tab.title },
			{ "Text", tab.text },
			{ "FilePath", JsonFile::ToJson(tab.filePath) },
			{ "Schema", JsonFile::ToJson(tab.schema) },
			{ "IsDirty", tab.isModified },
		});
	}
	const json content = { { "SqlTabs", std::move(tabs) }, { "SelectedTabIndex", state.selectedTab } };

	const std::lock_guard lock(fWriteMutex);
	return JsonFile::Write(PathFor(connectionId), content, true);
}


void
SessionStore::Delete(std::string_view connectionId)
{
	const std::lock_guard lock(fWriteMutex);
	std::error_code ignored;
	std::filesystem::remove(PathFor(connectionId), ignored);
}


std::filesystem::path
SessionStore::PathFor(std::string_view connectionId) const
{
	return fDirectory / JsonFile::NameForId(connectionId);
}

} // namespace spyhop
