#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/admin/Privileges.h"

namespace spyhop {

// A user account, or a role
struct Account {
	std::string userName;
	std::string host;
	// How it logs in, such as caching_sha2_password
	std::string plugin;
	// MariaDB keeps roles in the same list. They have no host and no password.
	bool isRole = false;

	// user@host, or the name of the role
	std::string DisplayName() const;

	// For SQL: 'user'@'host'
	std::string Quoted() const;

	bool IsSame(const Account& other) const { return userName == other.userName && host == other.host; }
};


// A statement of the administration pages
struct AdminStatement {
	std::string sql;
	// What the user sees, with passwords hidden. The other one must never be shown or logged.
	std::string shownSql;

	explicit AdminStatement(const std::string& sql) : sql(sql), shownSql(sql) {}
	AdminStatement(const std::string& sql, const std::string& shownSql) : sql(sql), shownSql(shownSql) {}
};


namespace AdminSql {

// Must run before statements with text that this app quoted: with NO_BACKSLASH_ESCAPES a backslash would not protect
// the character behind it, and a quote in a password would end it
extern const char* const kUseBackslashes;

// Without a password the account can log in without one
AdminStatement CreateUser(const Account& account, const std::string& password);
AdminStatement SetPassword(const Account& account, const std::string& password);
AdminStatement DropAccount(const Account& account);

// The statements that turn one set of privileges into another. Only what differs is granted or revoked, so privileges this
// app does not know stay as they are.
std::vector<AdminStatement> ChangePrivileges(const Account& account, const std::string& scope, const PrivilegeSet& before,
	const PrivilegeSet& after);

// SET GLOBAL name = value. Numbers and words such as ON stay bare, everything else is quoted. Throws std::invalid_argument
// when the name is not that of a variable.
AdminStatement SetGlobalVariable(const std::string& name, const std::string& value);

// Stops the statement of a connection, or closes the whole connection
AdminStatement Kill(int64_t connectionId, bool closeConnection);

} // namespace AdminSql

} // namespace spyhop
