// Tests of the administration pages' logic: privileges, statements, status and refresh rates
#include <doctest/doctest.h>

#include <algorithm>
#include <stdexcept>

#include "core/admin/AdminSql.h"
#include "core/admin/Privileges.h"
#include "core/admin/ServerAdmin.h"
#include "core/admin/StatusHistory.h"

using namespace spyhop;

namespace {

// A few lines of SHOW PRIVILEGES
PrivilegeCatalog
SampleCatalog()
{
	QueryTable table({ "Privilege", "Context", "Comment" });
	table.AddRow({ "Select", "Tables", "To retrieve rows from table" });
	table.AddRow({ "Insert", "Tables", "To insert data into tables" });
	table.AddRow({ "Update", "Tables", "To update existing rows" });
	table.AddRow({ "Delete", "Tables", "To delete existing rows" });
	table.AddRow({ "Delete versioning rows", "Tables", "" });
	table.AddRow({ "Create routine", "Databases", "" });
	table.AddRow({ "Execute", "Functions,Procedures", "" });
	table.AddRow({ "Event", "Server Admin", "To create, alter, drop and execute events" });
	table.AddRow({ "Super", "Server Admin", "" });
	table.AddRow({ "File", "File access on server", "" });
	table.AddRow({ "Binlog monitor", "Server", "" });
	table.AddRow({ "CONNECTION_ADMIN", "Server Admin", "" });
	table.AddRow({ "Usage", "Server Admin", "" });
	table.AddRow({ "Proxy", "Server Admin", "" });
	table.AddRow({ "Grant option", "Databases,Tables,Functions,Procedures", "" });
	return PrivilegeCatalog(table);
}


using Names = std::vector<std::string>;

Names
NamesFor(const PrivilegeCatalog& catalog, const std::string& scope)
{
	Names names;
	for (const Privilege& privilege : catalog.For(scope))
		names.push_back(privilege.name);
	return names;
}


Names
Shown(const std::vector<AdminStatement>& statements)
{
	Names texts;
	for (const AdminStatement& statement : statements)
		texts.push_back(statement.shownSql);
	return texts;
}


const Account kApp = { "app", "%", "", false };


// Answers every question with the same rows and keeps the SQL
class FakeSource : public QuerySource {
public:
	QueryTable answer;
	std::vector<std::string> asked;

	QueryTable Query(const std::string& sql, const std::vector<std::string>&) override
	{
		asked.push_back(sql);
		return answer;
	}
};

} // namespace


TEST_CASE("Privileges: the catalog comes from the server")
{
	const PrivilegeCatalog catalog = SampleCatalog();
	CHECK(NamesFor(catalog, "shop") == Names{ "CREATE ROUTINE", "DELETE", "DELETE HISTORY", "EVENT", "EXECUTE", "INSERT", "SELECT",
		"UPDATE" });
	CHECK(NamesFor(catalog, GrantScope::kGlobal) == Names{ "BINLOG MONITOR", "CONNECTION_ADMIN", "CREATE ROUTINE", "DELETE",
		"DELETE HISTORY", "EVENT", "EXECUTE", "FILE", "INSERT", "SELECT", "SUPER", "UPDATE" });
	CHECK(catalog.For("shop").back().description == "To update existing rows");
}


TEST_CASE("Privileges: a grant line is read")
{
	const PrivilegeCatalog catalog = SampleCatalog();
	std::optional<Grant> grant = Grant::Parse("GRANT SELECT, INSERT, UPDATE ON `shop`.* TO `app`@`%` WITH GRANT OPTION", catalog);
	REQUIRE(grant);
	CHECK(grant->scope == "shop");
	CHECK(grant->privileges == Names{ "SELECT", "INSERT", "UPDATE" });
	CHECK(grant->withGrantOption);

	// MySQL writes the newer ones without blanks
	grant = Grant::Parse("GRANT CONNECTION_ADMIN,SOMETHING_NEW,SUPER ON *.* TO `root`@`%`", catalog);
	REQUIRE(grant);
	CHECK(grant->scope == GrantScope::kGlobal);
	CHECK(grant->privileges == Names{ "CONNECTION_ADMIN", "SUPER" });
	CHECK_FALSE(grant->withGrantOption);

	// All means all that can be granted there
	grant = Grant::Parse("GRANT ALL PRIVILEGES ON *.* TO `root`@`localhost` IDENTIFIED BY PASSWORD '*12' WITH GRANT OPTION", catalog);
	REQUIRE(grant);
	CHECK(grant->privileges.size() == 12);
	CHECK(grant->withGrantOption);
	grant = Grant::Parse("GRANT ALL PRIVILEGES ON `shop`.* TO `app`@`%`", catalog);
	REQUIRE(grant);
	CHECK(grant->privileges.size() == 8);

	grant = Grant::Parse("GRANT USAGE ON *.* TO `app`@`%`", catalog);
	REQUIRE(grant);
	CHECK(grant->privileges.empty());

	// Privileges on columns are left out
	grant = Grant::Parse("GRANT SELECT (id, name), INSERT ON `shop`.* TO `u`@`%`", catalog);
	REQUIRE(grant);
	CHECK(grant->privileges == Names{ "INSERT" });
}


TEST_CASE("Privileges: names with special characters")
{
	const PrivilegeCatalog catalog = SampleCatalog();

	// The pattern stays as the server has it, so a change is for the same grant
	std::optional<Grant> grant = Grant::Parse("GRANT SELECT ON `my\\_db`.* TO `u`@`%`", catalog);
	REQUIRE(grant);
	CHECK(grant->scope == "my\\_db");
	CHECK(GrantScope::NameOf(grant->scope) == "my_db");
	CHECK(GrantScope::Quoted(grant->scope) == "`my\\_db`.*");
	CHECK(GrantScope::PatternFor("my_db%") == "my\\_db\\%");
	CHECK(GrantScope::Quoted(GrantScope::kGlobal) == "*.*");

	// The words of the statement can be in a name
	grant = Grant::Parse("GRANT SELECT ON `a`` ON TO b`.* TO `x TO y`@`%`", catalog);
	REQUIRE(grant);
	CHECK(grant->scope == "a` ON TO b");
	grant = Grant::Parse("GRANT SELECT ON *.* TO ` WITH GRANT OPTION`@`%`", catalog);
	REQUIRE(grant);
	CHECK_FALSE(grant->withGrantOption);

	// Other quotes, depending on the settings of the server
	grant = Grant::Parse("GRANT SELECT ON \"shop\".* TO 'u'@'%'", catalog);
	REQUIRE(grant);
	CHECK(grant->scope == "shop");
}


TEST_CASE("Privileges: other lines are not read")
{
	const PrivilegeCatalog catalog = SampleCatalog();
	for (const char* line : { "GRANT SELECT ON `shop`.`orders` TO `u`@`%`", "GRANT EXECUTE ON PROCEDURE `shop`.`p` TO `u`@`%`",
			"GRANT `reader`@`%` TO `u`@`%`", "GRANT PROXY ON ``@`%` TO `root`@`localhost` WITH GRANT OPTION",
			"REVOKE INSERT ON `mysql`.* FROM `u`@`%`", "GRANT", "not a grant at all" }) {
		CAPTURE(line);
		CHECK_FALSE(Grant::Parse(line, catalog));
	}
}


TEST_CASE("Privileges: the password hash is hidden")
{
	CHECK(Grant::WithoutSecrets("GRANT ALL PRIVILEGES ON *.* TO `root`@`%` IDENTIFIED BY PASSWORD '*AB''C' WITH GRANT OPTION")
		== "GRANT ALL PRIVILEGES ON *.* TO `root`@`%` IDENTIFIED BY PASSWORD '…' WITH GRANT OPTION");
	CHECK(Grant::WithoutSecrets("GRANT USAGE ON *.* TO `a`@`%` IDENTIFIED VIA x USING 'h1' OR y USING 'h2'")
		== "GRANT USAGE ON *.* TO `a`@`%` IDENTIFIED VIA x USING '…' OR y USING '…'");
	CHECK(Grant::WithoutSecrets("GRANT SELECT ON `x`.* TO `a`@`%`") == "GRANT SELECT ON `x`.* TO `a`@`%`");
}


TEST_CASE("Privileges: changes take away first and then grant")
{
	PrivilegeSet before;
	for (const char* name : { "SELECT", "DELETE", "DELETE" })
		before.Set(name, true);
	PrivilegeSet after = before;
	CHECK(AdminSql::ChangePrivileges(kApp, "shop", before, after).empty());
	after.Set("DELETE", false);
	after.Set("UPDATE", true);
	after.Set("INSERT", true);
	CHECK(Shown(AdminSql::ChangePrivileges(kApp, "shop", before, after)) == Names{ "REVOKE DELETE ON `shop`.* FROM 'app'@'%'",
		"GRANT INSERT, UPDATE ON `shop`.* TO 'app'@'%'" });

	// The grant option alone
	PrivilegeSet with = before;
	with.withGrantOption = true;
	CHECK(Shown(AdminSql::ChangePrivileges(kApp, "*.*", before, with)) == Names{ "GRANT USAGE ON *.* TO 'app'@'%' WITH GRANT OPTION" });
	CHECK(Shown(AdminSql::ChangePrivileges(kApp, "*.*", with, before)) == Names{ "REVOKE GRANT OPTION ON *.* FROM 'app'@'%'" });

	// Several lines can be for the same place
	const PrivilegeSet sum = PrivilegeSet::Of({ { "*.*", { "SELECT" }, false }, { "shop", { "INSERT" }, false },
		{ "*.*", { "SUPER", "FILE" }, true } }, "*.*");
	CHECK(sum.names == Names{ "FILE", "SELECT", "SUPER" });
	CHECK(sum.withGrantOption);
}


TEST_CASE("Accounts: passwords are only in the statement that runs")
{
	const AdminStatement created = AdminSql::CreateUser(kApp, "s3cret'pw\\");
	CHECK(created.sql == "CREATE USER 'app'@'%' IDENTIFIED BY 's3cret\\'pw\\\\'");
	CHECK(created.shownSql == "CREATE USER 'app'@'%' IDENTIFIED BY '********'");
	CHECK(AdminSql::CreateUser(kApp, "").shownSql == "CREATE USER 'app'@'%'");
	const AdminStatement changed = AdminSql::SetPassword(kApp, "new");
	CHECK(changed.sql == "ALTER USER 'app'@'%' IDENTIFIED BY 'new'");
	CHECK(changed.shownSql == "ALTER USER 'app'@'%' IDENTIFIED BY '********'");
}


TEST_CASE("Accounts: names are quoted, and a role has no host")
{
	CHECK(AdminSql::DropAccount({ "o'brien", "%", "", false }).sql == "DROP USER 'o\\'brien'@'%'");
	const Account role = { "reader", "", "", true };
	CHECK(AdminSql::DropAccount(role).sql == "DROP ROLE 'reader'");
	CHECK(role.DisplayName() == "reader");
	CHECK(kApp.DisplayName() == "app@%");
}


TEST_CASE("Variables: numbers and switches stay bare, other text is quoted")
{
	const auto sqlOf = [](const char* name, const char* value) { return AdminSql::SetGlobalVariable(name, value).sql; };
	CHECK(sqlOf("max_connections", " 500 ") == "SET GLOBAL max_connections = 500");
	CHECK(sqlOf("innodb_buffer_pool_size", "1G") == "SET GLOBAL innodb_buffer_pool_size = 1G");
	CHECK(sqlOf("long_query_time", "-1.5") == "SET GLOBAL long_query_time = -1.5");
	CHECK(sqlOf("event_scheduler", "off") == "SET GLOBAL event_scheduler = off");
	CHECK(sqlOf("sql_mode", "STRICT_TRANS_TABLES,NO_ZERO_DATE") == "SET GLOBAL sql_mode = 'STRICT_TRANS_TABLES,NO_ZERO_DATE'");
	CHECK(sqlOf("init_connect", "SET NAMES 'utf8'") == "SET GLOBAL init_connect = 'SET NAMES \\'utf8\\''");
	for (const char* text : { "", "1.", "1GB", "-", "1; DROP TABLE t", "0x10" })
		CHECK(sqlOf("x", text).ends_with("'"));
	CHECK_THROWS_AS(AdminSql::SetGlobalVariable("x = 1; DROP TABLE t; --", "1"), std::invalid_argument);
	CHECK_THROWS_AS(AdminSql::SetGlobalVariable("", "1"), std::invalid_argument);
}


TEST_CASE("Processes: rows are read by name, and only Sleep is sleeping")
{
	CHECK(AdminSql::Kill(42, false).sql == "KILL QUERY 42");
	CHECK(AdminSql::Kill(42, true).sql == "KILL 42");

	// MariaDB has one more column
	FakeSource source;
	source.answer = QueryTable({ "Id", "User", "Host", "db", "Command", "Time", "State", "Info", "Progress" });
	source.answer.AddRow({ "7", "app", "10.0.0.5:51234", std::nullopt, "sleep", "340", "", std::nullopt, "0.000" });
	source.answer.AddRow({ "8", "app", "10.0.0.5:51235", "shop", "Query", "2", "Sending data", "SELECT 1", "0.000" });
	source.answer.AddRow({ "9", "event_scheduler", "localhost", std::nullopt, "Daemon", std::nullopt, "", std::nullopt, "0.000" });
	const std::vector<ServerProcess> processes = ServerAdmin::ReadProcesses(source);
	REQUIRE(processes.size() == 3);
	CHECK(processes[0].IsSleeping());
	CHECK(processes[0].seconds == 340);
	CHECK_FALSE(processes[1].IsSleeping());
	CHECK(processes[1].schema == "shop");
	CHECK(processes[1].statement == "SELECT 1");
	CHECK_FALSE(processes[2].IsSleeping());
}


TEST_CASE("Accounts: only MariaDB is asked for roles")
{
	FakeSource source;
	source.answer = QueryTable({ "User", "Host", "plugin", "is_role" });
	source.answer.AddRow({ "reader", "", "", "Y" });
	source.answer.AddRow({ "app", "%", "mysql_native_password", "N" });
	const std::vector<Account> accounts = ServerAdmin::ReadAccounts(source, true);
	REQUIRE(accounts.size() == 2);
	CHECK(accounts[0].isRole);
	CHECK_FALSE(accounts[1].isRole);
	ServerAdmin::ReadAccounts(source, false);
	CHECK(source.asked[0].find("plugin, is_role") != std::string::npos);
	CHECK(source.asked[1].find("'N' AS is_role") != std::string::npos);
}


TEST_CASE("Status: rates are the change between two readings")
{
	StatusHistory history;
	history.Add({ { "Questions", "100" }, { "Bytes_received", "1000" }, { "Threads_connected", "3" }, { "Uptime", "50" } }, 10);
	CHECK(history.QueriesPerSecond().Samples().empty());
	REQUIRE(history.ConnectedThreads().Samples().size() == 1);
	CHECK(history.ConnectedThreads().Samples()[0].value == 3);

	history.Add({ { "Questions", "150" }, { "Bytes_received", "1000" }, { "Uptime", "52" } }, 12);
	REQUIRE(history.QueriesPerSecond().Samples().size() == 1);
	CHECK(history.QueriesPerSecond().Samples()[0].value == 25);
	CHECK(history.QueriesPerSecond().Samples()[0].seconds == 12);
	CHECK(history.BytesReceivedPerSecond().Samples()[0].value == 0);

	// A restarted server counts from zero again
	history.Add({ { "Questions", "5" }, { "Uptime", "1" } }, 14);
	CHECK(history.QueriesPerSecond().Samples().size() == 1);
	history.Add({ { "Questions", "9" }, { "Uptime", "3" } }, 16);
	REQUIRE(history.QueriesPerSecond().Samples().size() == 2);
	CHECK(history.QueriesPerSecond().Samples()[1].value == 2);

	// Old values leave
	for (int i = 0; i < 100; i++)
		history.Add({ { "Uptime", "3" } }, 20 + i);
	CHECK(history.ConnectedThreads().Samples().size() == MeasurementSeries::kMaxCount);
	CHECK(history.ConnectedThreads().Samples().back().seconds == 119);
}


TEST_CASE("Status: uptime and hit rate")
{
	StatusHistory history;
	CHECK(history.UptimeText() == "00:00:00");
	CHECK_FALSE(history.BufferPoolHitRate());
	history.Add({ { "uptime", "93784" }, { "Innodb_buffer_pool_read_requests", "200" }, { "Innodb_buffer_pool_reads", "1" } }, 0);
	CHECK(history.UptimeText() == "1 d 02:03:04");
	CHECK(history.BufferPoolHitRate() == 99.5);
	CHECK(history.Number("Uptime") == 93784);
	CHECK(history.Number("not there") == 0);
}


TEST_CASE("Refresh: the rate in use is always offered")
{
	CHECK(RefreshInterval::Choices(5) == std::vector<int>{ 1, 2, 5, 10, 30, 60 });
	CHECK(RefreshInterval::Choices(7) == std::vector<int>{ 1, 2, 5, 7, 10, 30, 60 });
	CHECK(RefreshInterval::Choices(300) == std::vector<int>{ 1, 2, 5, 10, 30, 60, 300 });
	CHECK(RefreshInterval::Clamp(0) == 1);
	CHECK(RefreshInterval::Clamp(100000) == 3600);
}
