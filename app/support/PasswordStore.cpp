#include "app/support/PasswordStore.h"

#include <Key.h>
#include <KeyStore.h>

namespace spyhop {

namespace {

constexpr const char* kKeyring = "Spyhop";

} // namespace


std::optional<std::string>
PasswordStore::Load(const std::string& connectionId) const
{
	BPasswordKey key;
	if (BKeyStore().GetKey(kKeyring, B_KEY_TYPE_PASSWORD, connectionId.c_str(), key) != B_OK)
		return std::nullopt;
	return std::string(key.Password());
}


bool
PasswordStore::Save(const std::string& connectionId, const std::string& name, const std::string& password) const
{
	// The keyring exists already except for the first time; adding it again only gives an error
	BKeyStore keyStore;
	keyStore.AddKeyring(kKeyring);

	// A key cannot be changed, only replaced
	Delete(connectionId);
	const BPasswordKey key(password.c_str(), B_KEY_PURPOSE_NETWORK, connectionId.c_str(), name.c_str());
	return keyStore.AddKey(kKeyring, key) == B_OK;
}


void
PasswordStore::Delete(const std::string& connectionId) const
{
	BKeyStore keyStore;
	BPasswordKey key;
	if (keyStore.GetKey(kKeyring, B_KEY_TYPE_PASSWORD, connectionId.c_str(), key) == B_OK)
		keyStore.RemoveKey(kKeyring, key);
}

} // namespace spyhop
