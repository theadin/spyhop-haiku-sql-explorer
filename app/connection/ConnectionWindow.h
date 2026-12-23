#pragma once

#include <memory>
#include <optional>
#include <string>

#include "app/support/ModalWindow.h"
#include "app/support/TaskQueue.h"
#include "core/model/ConnectionProfile.h"

class BButton;
class BCheckBox;
class BMenuField;
class BStringView;
class BTextControl;
class BTextView;

namespace spyhop {

// Creates or edits a saved connection. It works on a copy, so Cancel changes nothing.
class ConnectionWindow : public ModalWindow {
public:
	explicit ConnectionWindow(const ConnectionProfile& profile);

	// Shows the dialog; false when the user cancelled
	static bool Edit(BWindow* owner, ConnectionProfile& profile, std::optional<std::string>& newPassword);

	void MessageReceived(BMessage* message) override;

private:
	// Reads the fields. Empty when a field is missing or wrong; the reason is then shown and the field gets the focus.
	std::optional<ConnectionProfile> ReadFields();
	void ShowStatus(const std::string& text, color_which colour);
	void TestConnection();
	void Accept();

	// The password is only read from the key store when it is needed. Empty when the user typed nothing.
	std::optional<std::string> TypedPassword() const;

	ConnectionProfile fProfile;
	std::optional<std::string> fNewPassword;
	std::shared_ptr<TaskQueue> fTasks;

	BTextControl* fName;
	BTextControl* fHost;
	BTextControl* fPort;
	BTextControl* fUserName;
	BTextControl* fPassword;
	BCheckBox* fStorePassword;
	BTextControl* fDefaultSchema;
	BMenuField* fSslMode;
	BTextControl* fTimeout;
	BCheckBox* fCompression;
	BTextView* fStatus;
	BButton* fTestButton;
};


// Asks for the password of a connection that has none saved
class PasswordWindow : public ModalWindow {
public:
	// Empty when the user cancelled. shouldSave is what the "Save password" box says when the dialog opens, and
	// afterwards what the user chose.
	static std::optional<std::string> Ask(BWindow* owner, const ConnectionProfile& profile, bool& shouldSave);

	void MessageReceived(BMessage* message) override;

private:
	PasswordWindow(const ConnectionProfile& profile, bool shouldSave);

	BTextControl* fPassword;
	BCheckBox* fSave;
};

} // namespace spyhop
