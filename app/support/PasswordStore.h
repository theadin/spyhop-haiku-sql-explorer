#pragma once

#include <optional>
#include <string>

namespace spyhop {

// Keeps the passwords of the connections in Haiku's key store, in a keyring of their own.
//
// Haiku can ask the user whether Spyhop may use the key store, and the functions wait for that answer. So call them on a
// worker's thread and not on a window's thread.
class PasswordStore {
public:
	// Empty when there is none, or when the user did not allow it
	std::optional<std::string> Load(const std::string& connectionId) const;

	// Replaces the saved password. False when it could not be saved. The name helps the user to recognise the key.
	bool Save(const std::string& connectionId, const std::string& name, const std::string& password) const;

	void Delete(const std::string& connectionId) const;
};

} // namespace spyhop
