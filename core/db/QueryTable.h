#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace spyhop {

// A small query result in memory, for the app's own queries. Values are read by column name and never by position,
// because the two servers and their versions do not always return the same columns.
class QueryTable {
public:
	using Row = std::vector<std::optional<std::string>>;

	explicit QueryTable(std::vector<std::string> columnNames = {});

	void AddRow(Row row) { fRows.push_back(std::move(row)); }
	int RowCount() const { return static_cast<int>(fRows.size()); }

	const std::vector<std::string>& ColumnNames() const { return fColumnNames; }

	// False for a column this server does not have
	bool HasColumn(std::string_view column) const;

	// The value, or empty when it is NULL or the server did not return such a column. Letter case of the name does not
	// matter.
	std::optional<std::string> Value(int row, std::string_view column) const;

	// The value, with empty text for NULL
	std::string Text(int row, std::string_view column) const;

	// The value as a whole number, or empty when it is NULL or not a number
	std::optional<int64_t> Number(int row, std::string_view column) const;

private:
	std::vector<std::string> fColumnNames;
	std::vector<Row> fRows;
};


// Something the app's own queries can be sent to: a DbSession, or a fake in the tests
class QuerySource {
public:
	virtual ~QuerySource() = default;

	// Runs one statement. Every "?" in it stands for a parameter; the values travel apart from the SQL text, so they never
	// need quoting. Throws DbError.
	virtual QueryTable Query(const std::string& sql, const std::vector<std::string>& parameters = {}) = 0;
};

} // namespace spyhop
