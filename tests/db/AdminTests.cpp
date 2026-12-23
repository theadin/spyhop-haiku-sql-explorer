// Tests of the administration pages' reading and writing against a real MySQL or MariaDB server
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/admin/ServerAdmin.h"
#include "core/db/DbError.h"
#include "core/db/DbSession.h"
#include "core/db/ServerVersion.h"
#include "tests/db/TestServer.h"

using namespace spyhop;

namespace {

// A session of an administrator, and an account that is dropped at the end
class Admin {
public:
	explicit Admin(const std::string& userName = "spyhop o'db")
		:
		server(TestServer::AdminFromEnvironment()),
		session(server.profile, server.password),
		isMariaDb(IsMariaDbVersion(session.Query("SELECT VERSION() AS v").Text(0, "v"))),
		account({ userName, "%", "", false })
	{
		session.Query("DROP USER IF EXISTS " + account.Quoted());
	}

	~Admin() { session.Query("DROP USER IF EXISTS " + account.Quoted()); }

	void
	Run(const std::vector<AdminStatement>& statements)
	{
		for (const AdminStatement& statement : statements) {
			CAPTURE(statement.shownSql);
			try {
				session.Query(statement.sql);
			} catch (const DbError& error) {
				FAIL(std::string(error.what()));
			}
		}
	}

	std::vector<Grant>
	Grants()
	{
		std::vector<Grant> grants;
		for (const std::string& line : ServerAdmin::ReadGrants(session, account)) {
			if (const std::optional<Grant> grant = Grant::Parse(line, catalog))
				grants.push_back(*grant);
		}
		return grants;
	}

	// Whether the account can log in with a password
	bool
	CanLogIn(const std::string& password)
	{
		ConnectionProfile profile = server.profile;
		profile.userName = account.userName;
		profile.defaultSchema.reset();
		try {
			DbSession login(profile, password);
			return true;
		} catch (const DbError&) {
			return false;
		}
	}

	const TestServer server;
	DbSession session;
	const bool isMariaDb;
	const Account account;
	const PrivilegeCatalog catalog = ServerAdmin::ReadPrivileges(session);
};

} // namespace


TEST_CASE("Admin: an account is made, gets another password, and is dropped")
{
	Admin admin;
	const std::string password = "a'b\\c\"ü 1";
	admin.Run({ AdminSql::CreateUser(admin.account, password) });
	CHECK(admin.CanLogIn(password));
	CHECK_FALSE(admin.CanLogIn("wrong"));
	admin.Run({ AdminSql::SetPassword(admin.account, "another") });
	CHECK(admin.CanLogIn("another"));
	CHECK_FALSE(admin.CanLogIn(password));

	const auto isListed = [&] {
		const std::vector<Account> accounts = ServerAdmin::ReadAccounts(admin.session, admin.isMariaDb);
		return std::any_of(accounts.begin(), accounts.end(), [&](const Account& account) { return account.IsSame(admin.account); });
	};
	CHECK(isListed());
	admin.Run({ AdminSql::DropAccount(admin.account) });
	CHECK_FALSE(isListed());
}


TEST_CASE("Admin: a password stays right when the server does not use backslashes")
{
	Admin admin;
	admin.session.Query("SET SESSION sql_mode = CONCAT(@@SESSION.sql_mode, ',NO_BACKSLASH_ESCAPES')");
	admin.Run({ AdminStatement(AdminSql::kUseBackslashes), AdminSql::CreateUser(admin.account, "x'y\\z") });
	CHECK(admin.CanLogIn("x'y\\z"));
}


TEST_CASE("Admin: every privilege of the server can be granted, read back and taken away")
{
	// This runs at the same time as the other tests
	Admin admin("spyhop_db_rights");
	admin.Run({ AdminSql::CreateUser(admin.account, "x") });
	const std::string schema = GrantScope::PatternFor(*admin.server.profile.defaultSchema);
	for (const std::string& scope : { std::string(GrantScope::kGlobal), schema }) {
		const std::vector<Privilege> privileges = admin.catalog.For(scope);
		CHECK(privileges.size() > 15);

		// One at a time, so a name that the server lists and reports differently is found
		const PrivilegeSet none;
		for (const Privilege& privilege : privileges) {
			CAPTURE(privilege.name);
			PrivilegeSet one;
			one.Set(privilege.name, true);
			admin.Run(AdminSql::ChangePrivileges(admin.account, scope, none, one));
			CHECK(PrivilegeSet::Of(admin.Grants(), scope).names == one.names);
			admin.Run(AdminSql::ChangePrivileges(admin.account, scope, one, none));
		}
		CHECK(PrivilegeSet::Of(admin.Grants(), scope) == none);

		// All of them, which most servers report as ALL PRIVILEGES
		PrivilegeSet all;
		for (const Privilege& privilege : privileges)
			all.Set(privilege.name, true);
		all.withGrantOption = true;
		admin.Run(AdminSql::ChangePrivileges(admin.account, scope, none, all));
		CHECK(PrivilegeSet::Of(admin.Grants(), scope) == all);
		PrivilegeSet fewer = all;
		fewer.Set("SELECT", false);
		admin.Run(AdminSql::ChangePrivileges(admin.account, scope, all, fewer));
		CHECK(PrivilegeSet::Of(admin.Grants(), scope) == fewer);
		admin.Run(AdminSql::ChangePrivileges(admin.account, scope, fewer, none));
		CHECK(PrivilegeSet::Of(admin.Grants(), scope) == none);
	}
}


TEST_CASE("Admin: roles of MariaDB are listed and dropped")
{
	Admin admin;
	if (!admin.isMariaDb)
		return;
	const Account role = { "spyhop_db_role", "", "", true };
	admin.session.Query("CREATE OR REPLACE ROLE spyhop_db_role");
	const std::vector<Account> accounts = ServerAdmin::ReadAccounts(admin.session, true);
	const auto found = std::find_if(accounts.begin(), accounts.end(), [&](const Account& account) { return account.IsSame(role); });
	REQUIRE(found != accounts.end());
	CHECK(found->isRole);
	CHECK_FALSE(ServerAdmin::ReadGrants(admin.session, role).empty());
	admin.Run({ AdminSql::DropAccount(role) });
}


TEST_CASE("Admin: status, variables and processes")
{
	Admin admin;
	const ServerValues status = ServerAdmin::ReadStatus(admin.session);
	for (const char* name : { "Uptime", "Questions", "Bytes_received", "Bytes_sent", "Threads_connected", "Threads_running",
			"Connections", "Max_used_connections", "Slow_queries", "Innodb_buffer_pool_read_requests",
			"Innodb_buffer_pool_reads" }) {
		CAPTURE(name);
		CHECK(status.contains(name));
	}

	// A global variable is changed and put back
	const std::string before = ServerAdmin::ReadVariables(admin.session, true).at("long_query_time");
	admin.Run({ AdminSql::SetGlobalVariable("long_query_time", "12.5") });
	CHECK(ServerAdmin::ReadVariables(admin.session, true).at("long_query_time") == "12.500000");
	CHECK(ServerAdmin::ReadVariables(admin.session, false).at("long_query_time") == before);
	admin.Run({ AdminSql::SetGlobalVariable("long_query_time", before) });

	// Another connection is listed and closed
	DbSession other(admin.server.profile, admin.server.password);
	const int64_t id = other.Query("SELECT CONNECTION_ID() AS id").Number(0, "id").value();
	const std::vector<ServerProcess> processes = ServerAdmin::ReadProcesses(admin.session);
	const auto found = std::find_if(processes.begin(), processes.end(), [&](const ServerProcess& process) { return process.id == id; });
	REQUIRE(found != processes.end());
	CHECK(found->IsSleeping());
	CHECK(found->user == admin.server.profile.userName);
	admin.Run({ AdminSql::Kill(id, true) });
	CHECK_FALSE(other.Ping());
}
