#pragma once

#include <optional>
#include <string>

namespace spyhop {

// How a connection is encrypted. The same choices as in the C# app.
enum class SslMode {
	None,			// never
	Preferred,		// when the server offers it
	Required,		// always; the certificate is not checked
	VerifyCA,		// always, and the certificate must come from a trusted authority
	VerifyFull		// and it must also be made out to the host name
};

// The name in the connections file: "Preferred"
const char* ToText(SslMode mode);

// Reads the name in any letter case. An unknown name gives Required: a typo in a file that was edited by hand must not
// lead to a connection without encryption.
SslMode SslModeFromText(const std::string& text);


// A saved server connection
struct ConnectionProfile {
	// A GUID that never changes; it names the files that belong to the connection. A new profile has its own.
	std::string id = NewId();

	std::string name = "New Connection";
	std::string host = "127.0.0.1";
	int port = 3306;
	std::string userName = "root";

	// True when the password is kept in the Haiku key store. The connections file never has a password.
	bool storePassword = false;

	// Schema that is selected after connecting
	std::optional<std::string> defaultSchema;

	SslMode sslMode = SslMode::Preferred;
	int connectTimeoutSeconds = 15;

	// Compresses the data between the app and the server. That helps with large results over a slow link, and costs time on
	// a fast one.
	bool useCompression = false;

	// "user@host:port", shown in the connection list
	std::string Summary() const;

	// A copy with its own id and "(copy)" behind the name
	ConnectionProfile Duplicate() const;

	// A new random GUID: "0f8fad5b-d9cb-469f-a165-70867728950e"
	static std::string NewId();
};

} // namespace spyhop
