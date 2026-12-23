// Starts the database tests. They need a real server; see tests/servers.env.example and tools/db-tests.sh.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstdio>

#include "core/db/DbSession.h"
#include "tests/db/TestServer.h"

int
main(int argumentCount, char** arguments)
{
	// The tests create and drop things, so they only run in a schema that was made for them
	const TestServer server = TestServer::FromEnvironment();
	if (server.profile.host.empty() || server.profile.userName.empty()) {
		std::fprintf(stderr, "Set SPYHOP_TEST_HOST and SPYHOP_TEST_USER first (see tests/servers.env.example).\n");
		return 2;
	}
	if (!server.profile.defaultSchema->starts_with("spyhop_test")) {
		std::fprintf(stderr, "SPYHOP_TEST_SCHEMA must be a schema whose name starts with \"spyhop_test\".\n");
		return 2;
	}

#ifdef SPYHOP_PLUGIN_DIRECTORY
	spyhop::DbSession::SetPluginDirectory(SPYHOP_PLUGIN_DIRECTORY);
#endif
	return doctest::Context(argumentCount, arguments).run();
}
