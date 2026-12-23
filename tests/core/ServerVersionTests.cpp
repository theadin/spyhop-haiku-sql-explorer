// Ported from TableDdlGeneratorTests.Server_version_text_tells_MariaDB_from_MySQL in the C# app.
#include <doctest/doctest.h>

#include "core/db/ServerVersion.h"

using spyhop::IsMariaDbVersion;

TEST_CASE("Server version text tells MariaDB from MySQL")
{
	CHECK(IsMariaDbVersion("10.11.6-MariaDB"));
	CHECK(IsMariaDbVersion("5.5.5-10.6.12-MariaDB-1:10.6.12+maria~ubu2004"));
	CHECK_FALSE(IsMariaDbVersion("8.0.36"));
	CHECK_FALSE(IsMariaDbVersion(""));
}

TEST_CASE("MariaDB is recognised whatever the letter case")
{
	CHECK(IsMariaDbVersion("11.4.2-mariadb"));
	CHECK(IsMariaDbVersion("11.4.2-MARIADB-log"));
}

TEST_CASE("Version texts seen on real servers during the Phase 0 test")
{
	CHECK(IsMariaDbVersion("10.11.19-MariaDB-ubu2204"));
	CHECK_FALSE(IsMariaDbVersion("8.0.46"));
}
