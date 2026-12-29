#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/store/SettingsStore.h"

namespace spyhop {

// What the user typed in the Preferences window, and the check of it
struct PreferencesForm {
	enum class Field {
		RowLimit,
		EditorFontSize,
		RefreshSeconds
	};

	// The first field that is wrong, and what to tell the user about it
	struct Problem {
		Field field;
		std::string text;
	};

	std::string rowLimit;
	std::string editorFontSize;
	std::string refreshSeconds;
	bool startTabsInManualCommit = false;

	// The form as it looks when the window opens
	static PreferencesForm From(const AppSettings& settings);

	// Puts the values into the settings. When one of them is wrong, the settings stay as they are and the problem is
	// returned. Settings that are not in the window are never touched.
	std::optional<Problem> ApplyTo(AppSettings& settings) const;
};


namespace RowLimit {

// The choices for the most rows of a result, with the one in use among them. "No limit" (0) is the last one.
std::vector<int> Choices(int current);

} // namespace RowLimit

} // namespace spyhop
