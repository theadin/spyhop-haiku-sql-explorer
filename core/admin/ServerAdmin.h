#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/admin/AdminSql.h"
#include "core/text/Ascii.h"

namespace spyhop {

// A row of SHOW FULL PROCESSLIST
struct ServerProcess {
	int64_t id = 0;
	std::string user;
	std::string host;
	std::string schema;
	std::string command;
	int64_t seconds = 0;
	std::string state;
	std::string statement;

	// True for a connection that waits for its client to send something
	bool IsSleeping() const { return Ascii::EqualsIgnoreCase(command, "Sleep"); }
};


// Names and values of variables or counters
using ServerValues = std::map<std::string, std::string, Ascii::LessIgnoreCase>;


// What the administration pages read. The functions wait for the server and throw DbError.
namespace ServerAdmin {

// The user needs the right to read mysql.user
std::vector<Account> ReadAccounts(QuerySource& source, bool isMariaDb);

// The lines of SHOW GRANTS
std::vector<std::string> ReadGrants(QuerySource& source, const Account& account);
PrivilegeCatalog ReadPrivileges(QuerySource& source);

// Without the right PROCESS these are only the user's own connections
std::vector<ServerProcess> ReadProcesses(QuerySource& source);

ServerValues ReadStatus(QuerySource& source);
ServerValues ReadVariables(QuerySource& source, bool isGlobal);

} // namespace ServerAdmin

} // namespace spyhop
