#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/db/QueryTable.h"

namespace spyhop {

// Where privileges are granted: "*.*" for the whole server, or the pattern of a schema as the server keeps it. In a
// pattern "_" and "%" are wildcards unless a backslash stands before them.
namespace GrantScope {

inline constexpr const char* kGlobal = "*.*";

// The pattern that means exactly this schema: "my_db" gives "my\_db"
std::string PatternFor(std::string_view schema);

// The name of a pattern as people read it: "my\_db" gives "my_db"
std::string NameOf(std::string_view pattern);

// For SQL: *.* or `my\_db`.*
std::string Quoted(const std::string& scope);

} // namespace GrantScope


struct Privilege {
	// In capitals, as SHOW GRANTS writes it
	std::string name;
	// False for one that can only be granted for the whole server
	bool isForSchemas = false;
	// What the server says about it; empty for the newer ones of MySQL
	std::string description;
};


// The privileges a server knows. MySQL and MariaDB have different ones, and every version adds some, so the list comes
// from the server.
class PrivilegeCatalog {
public:
	PrivilegeCatalog() = default;

	// Reads the result of SHOW PRIVILEGES
	explicit PrivilegeCatalog(const QueryTable& serverList);

	// What can be granted there, in alphabetical order
	std::vector<Privilege> For(const std::string& scope) const;
	bool Contains(std::string_view name) const;

private:
	std::vector<Privilege> fPrivileges;
};


// One line of SHOW GRANTS
struct Grant {
	std::string scope;
	std::vector<std::string> privileges;
	bool withGrantOption = false;

	// Empty for a line that the privileges page does not handle: roles, and privileges on single tables or routines. Such
	// lines are never changed. Privileges on single columns are left out, and so are those that are not in the catalog.
	static std::optional<Grant> Parse(std::string_view line, const PrivilegeCatalog& catalog);

	// The line without the password hash that MariaDB shows in it
	static std::string WithoutSecrets(std::string_view line);
};


// What an account may do at one place
struct PrivilegeSet {
	// Sorted
	std::vector<std::string> names;
	bool withGrantOption = false;

	bool Has(std::string_view name) const;
	void Set(const std::string& name, bool isGranted);

	bool operator==(const PrivilegeSet&) const = default;

	// Adds up all lines for the scope
	static PrivilegeSet Of(const std::vector<Grant>& grants, const std::string& scope);
};

} // namespace spyhop
