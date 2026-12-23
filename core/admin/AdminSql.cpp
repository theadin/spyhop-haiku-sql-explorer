#include "core/admin/AdminSql.h"

#include <algorithm>
#include <iterator>
#include <stdexcept>

#include "core/sql/SqlLiteral.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

const std::string kHiddenPassword = "'********'";


std::string
Joined(const std::vector<std::string>& names)
{
	std::string text;
	for (const std::string& name : names)
		text += (text.empty() ? "" : ", ") + name;
	return text;
}


// 100, -1, 1.5, 16M, or a word that stands for a setting
bool
IsBareValue(const std::string& value)
{
	for (const char* word : { "ON", "OFF", "TRUE", "FALSE", "DEFAULT" }) {
		if (Ascii::EqualsIgnoreCase(value, word))
			return true;
	}
	size_t position = !value.empty() && (value[0] == '-' || value[0] == '+') ? 1 : 0;
	const auto skipDigits = [&] {
		const size_t start = position;
		while (position < value.size() && Ascii::IsDigit(value[position]))
			position++;
		return position > start;
	};
	if (!skipDigits())
		return false;
	if (position < value.size() && value[position] == '.') {
		position++;
		if (!skipDigits())
			return false;
	}
	if (position + 1 == value.size() && std::string_view("KMGTkmgt").find(value[position]) != std::string_view::npos)
		position++;
	return position == value.size();
}

} // namespace


std::string
Account::DisplayName() const
{
	return isRole ? userName : userName + "@" + host;
}


std::string
Account::Quoted() const
{
	return isRole ? SqlLiteral::Quote(userName) : SqlLiteral::Account(userName, host);
}


const char* const AdminSql::kUseBackslashes
	= "SET SESSION sql_mode = REPLACE(@@SESSION.sql_mode, 'NO_BACKSLASH_ESCAPES', '')";


AdminStatement
AdminSql::CreateUser(const Account& account, const std::string& password)
{
	const std::string start = "CREATE USER " + account.Quoted();
	if (password.empty())
		return AdminStatement(start);

	// The servers accept no parameter here, so the password is in the text
	return { start + " IDENTIFIED BY " + SqlLiteral::Quote(password), start + " IDENTIFIED BY " + kHiddenPassword };
}


AdminStatement
AdminSql::SetPassword(const Account& account, const std::string& password)
{
	const std::string start = "ALTER USER " + account.Quoted() + " IDENTIFIED BY ";
	return { start + SqlLiteral::Quote(password), start + kHiddenPassword };
}


AdminStatement
AdminSql::DropAccount(const Account& account)
{
	return AdminStatement((account.isRole ? "DROP ROLE " : "DROP USER ") + account.Quoted());
}


std::vector<AdminStatement>
AdminSql::ChangePrivileges(const Account& account, const std::string& scope, const PrivilegeSet& before,
	const PrivilegeSet& after)
{
	std::vector<std::string> revoked;
	std::vector<std::string> granted;
	std::set_difference(before.names.begin(), before.names.end(), after.names.begin(), after.names.end(),
		std::back_inserter(revoked));
	std::set_difference(after.names.begin(), after.names.end(), before.names.begin(), before.names.end(),
		std::back_inserter(granted));

	// What is taken away comes first
	const std::string target = " ON " + GrantScope::Quoted(scope);
	std::vector<AdminStatement> statements;
	if (!revoked.empty())
		statements.emplace_back("REVOKE " + Joined(revoked) + target + " FROM " + account.Quoted());
	if (before.withGrantOption && !after.withGrantOption)
		statements.emplace_back("REVOKE GRANT OPTION" + target + " FROM " + account.Quoted());
	const bool addsGrantOption = !before.withGrantOption && after.withGrantOption;
	if (!granted.empty() || addsGrantOption) {
		statements.emplace_back("GRANT " + (granted.empty() ? "USAGE" : Joined(granted)) + target + " TO " + account.Quoted()
			+ (addsGrantOption ? " WITH GRANT OPTION" : ""));
	}
	return statements;
}


AdminStatement
AdminSql::SetGlobalVariable(const std::string& name, const std::string& value)
{
	// The name stands in the statement as it is. A variable can belong to a plugin or a key cache: "hot.key_buffer_size".
	const bool isName = !name.empty() && std::all_of(name.begin(), name.end(), [](char character) {
		return Ascii::IsLetter(character) || Ascii::IsDigit(character) || character == '_' || character == '.';
	});
	if (!isName)
		throw std::invalid_argument("\"" + name + "\" is not the name of a variable.");
	const std::string trimmed(Ascii::Trim(value));
	return AdminStatement("SET GLOBAL " + name + " = " + (IsBareValue(trimmed) ? trimmed : SqlLiteral::Quote(value)));
}


AdminStatement
AdminSql::Kill(int64_t connectionId, bool closeConnection)
{
	return AdminStatement((closeConnection ? "KILL " : "KILL QUERY ") + std::to_string(connectionId));
}

} // namespace spyhop
