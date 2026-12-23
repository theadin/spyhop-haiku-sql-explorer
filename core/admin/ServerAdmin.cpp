#include "core/admin/ServerAdmin.h"

namespace spyhop {

namespace {

ServerValues
ReadValues(QuerySource& source, const std::string& sql)
{
	const QueryTable table = source.Query(sql);
	ServerValues values;
	for (int row = 0; row < table.RowCount(); row++)
		values[table.Text(row, "Variable_name")] = table.Text(row, "Value");
	return values;
}

} // namespace


std::vector<Account>
ServerAdmin::ReadAccounts(QuerySource& source, bool isMariaDb)
{
	// MySQL's roles are ordinary accounts that cannot log in
	const std::string role = isMariaDb ? "is_role" : "'N' AS is_role";
	const QueryTable table = source.Query("SELECT User, Host, plugin, " + role + " FROM mysql.user ORDER BY User, Host");
	std::vector<Account> accounts;
	for (int row = 0; row < table.RowCount(); row++) {
		accounts.push_back({ table.Text(row, "User"), table.Text(row, "Host"), table.Text(row, "plugin"),
			table.Text(row, "is_role") == "Y" });
	}
	return accounts;
}


std::vector<std::string>
ServerAdmin::ReadGrants(QuerySource& source, const Account& account)
{
	// The only column is called "Grants for user@host"
	const QueryTable table = source.Query("SHOW GRANTS FOR " + account.Quoted());
	std::vector<std::string> lines;
	for (int row = 0; row < table.RowCount() && !table.ColumnNames().empty(); row++)
		lines.push_back(table.Text(row, table.ColumnNames().front()));
	return lines;
}


PrivilegeCatalog
ServerAdmin::ReadPrivileges(QuerySource& source)
{
	return PrivilegeCatalog(source.Query("SHOW PRIVILEGES"));
}


std::vector<ServerProcess>
ServerAdmin::ReadProcesses(QuerySource& source)
{
	const QueryTable table = source.Query("SHOW FULL PROCESSLIST");
	std::vector<ServerProcess> processes;
	for (int row = 0; row < table.RowCount(); row++) {
		ServerProcess process;
		process.id = table.Number(row, "Id").value_or(0);
		process.user = table.Text(row, "User");
		process.host = table.Text(row, "Host");
		process.schema = table.Text(row, "db");
		process.command = table.Text(row, "Command");
		process.seconds = table.Number(row, "Time").value_or(0);
		process.state = table.Text(row, "State");
		process.statement = table.Text(row, "Info");
		processes.push_back(process);
	}
	return processes;
}


ServerValues
ServerAdmin::ReadStatus(QuerySource& source)
{
	return ReadValues(source, "SHOW GLOBAL STATUS");
}


ServerValues
ServerAdmin::ReadVariables(QuerySource& source, bool isGlobal)
{
	return ReadValues(source, isGlobal ? "SHOW GLOBAL VARIABLES" : "SHOW SESSION VARIABLES");
}

} // namespace spyhop
