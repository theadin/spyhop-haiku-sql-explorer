#pragma once

#include <cstdlib>
#include <string>

#include "core/model/ConnectionProfile.h"

// The server the database tests run against. It comes from environment variables, so the password never shows up in the
// list of running programs.
struct TestServer {
	spyhop::ConnectionProfile profile;
	std::string password;

	// True when the server offers TLS. Its certificate must be self-signed, because a test checks that it is refused.
	bool hasTls = false;

	static TestServer
	FromEnvironment()
	{
		TestServer server;
		server.profile.host = Value("SPYHOP_TEST_HOST");
		server.profile.port = std::atoi(Value("SPYHOP_TEST_PORT", "3306").c_str());
		server.profile.userName = Value("SPYHOP_TEST_USER");
		server.profile.defaultSchema = Value("SPYHOP_TEST_SCHEMA");
		server.password = Value("SPYHOP_TEST_PASSWORD");
		server.hasTls = Value("SPYHOP_TEST_TLS") == "yes";
		return server;
	}

private:
	static std::string
	Value(const char* name, const char* fallback = "")
	{
		const char* value = std::getenv(name);
		return value != nullptr ? value : fallback;
	}
};
