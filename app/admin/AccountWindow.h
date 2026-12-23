#pragma once

#include <optional>
#include <string>

#include "app/support/ModalWindow.h"

class BTextControl;

namespace spyhop {

// Asks for the name, the host and the password of a new account, or only for a new password. The password is typed twice.
class AccountWindow : public ModalWindow {
public:
	struct Answer {
		std::string userName;
		std::string host;
		std::string password;
	};

	// Empty when the user cancelled
	static std::optional<Answer> AskForAccount(BWindow* owner);
	static std::optional<std::string> AskForPassword(BWindow* owner, const std::string& accountName);

	void MessageReceived(BMessage* message) override;

private:
	// Without a name it asks for a new account
	explicit AccountWindow(const std::optional<std::string>& accountName);

	void Accept();

	// Null when only a password is asked for
	BTextControl* fUserName = nullptr;
	BTextControl* fHost = nullptr;
	BTextControl* fPassword;
	BTextControl* fRepeated;
};

} // namespace spyhop
