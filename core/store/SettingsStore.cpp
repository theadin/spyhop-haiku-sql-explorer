#include "core/store/SettingsStore.h"

#include <algorithm>

#include "core/admin/StatusHistory.h"
#include "core/store/JsonFile.h"

namespace spyhop {

using JsonFile::ValueOr;
using nlohmann::json;

namespace {

constexpr double kMinFontSize = 6;
constexpr double kMaxFontSize = 72;

} // namespace


SettingsStore::SettingsStore(const std::filesystem::path& dataDirectory)
	:
	fPath(dataDirectory / "settings.json")
{
}


AppSettings
SettingsStore::Load() const
{
	const json content = JsonFile::Read(fPath).value_or(json::object());
	AppSettings settings;
	settings.rowLimit = std::max(0, ValueOr(content, "RowLimit", settings.rowLimit));
	settings.editorFontSize = std::clamp(ValueOr(content, "EditorFontSize", settings.editorFontSize), kMinFontSize, kMaxFontSize);
	settings.refreshSeconds = RefreshInterval::Clamp(ValueOr(content, "RefreshSeconds", settings.refreshSeconds));
	settings.startTabsInManualCommit = ValueOr(content, "StartTabsInManualCommit", false);
	settings.acceptedDisclaimerVersion = ValueOr(content, "AcceptedDisclaimerVersion", settings.acceptedDisclaimerVersion);
	settings.reopenConnections = ValueOr(content, "ReopenConnectionsOnStart", false);
	settings.reopenResults = ValueOr(content, "ReopenResultsOnStart", false);
	return settings;
}


bool
SettingsStore::Save(const AppSettings& settings) const
{
	json content = JsonFile::Read(fPath).value_or(json::object());
	if (!content.is_object())
		content = json::object();
	content["RowLimit"] = settings.rowLimit;
	content["EditorFontSize"] = settings.editorFontSize;
	content["RefreshSeconds"] = settings.refreshSeconds;
	content["StartTabsInManualCommit"] = settings.startTabsInManualCommit;
	content["AcceptedDisclaimerVersion"] = settings.acceptedDisclaimerVersion;
	content["ReopenConnectionsOnStart"] = settings.reopenConnections;
	content["ReopenResultsOnStart"] = settings.reopenResults;
	return JsonFile::Write(fPath, content, true);
}

} // namespace spyhop
