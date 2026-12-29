#pragma once

#include <optional>

#include "app/support/ModalWindow.h"
#include "core/store/SettingsStore.h"

class BCheckBox;
class BTextControl;

namespace spyhop {

// The preferences that apply to every connection. It works on a copy, so Cancel changes nothing.
class PreferencesWindow : public ModalWindow {
public:
	// The changed settings, or empty when the user cancelled. Nothing is saved here.
	static std::optional<AppSettings> Edit(BWindow* owner, const AppSettings& settings);

	void MessageReceived(BMessage* message) override;

private:
	explicit PreferencesWindow(const AppSettings& settings);

	void Accept();

	AppSettings fSettings;

	BTextControl* fRowLimit;
	BTextControl* fFontSize;
	BTextControl* fRefresh;
	BCheckBox* fManualCommit;
};

} // namespace spyhop
