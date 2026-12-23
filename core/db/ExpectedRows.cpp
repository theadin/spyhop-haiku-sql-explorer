#include "core/db/ExpectedRows.h"

#include <algorithm>
#include <vector>

#include "core/sql/JoinContextParser.h"
#include "core/sql/SqlLimit.h"
#include "core/sql/SqlTokenizer.h"

namespace spyhop::ExpectedRows {

std::optional<WholeTable>
FindWholeTable(std::string_view sql)
{
	const std::vector<SqlToken> tokens = SqlTokenizer::Tokenize(sql);
	if (tokens.empty() || !tokens[0].IsWord("SELECT"))
		return std::nullopt;

	// The select list: plain columns up to FROM
	size_t position = 1;
	while (position < tokens.size() && !tokens[position].IsWord("FROM")) {
		const SqlToken& token = tokens[position++];
		if (token.IsSymbol('(') || token.IsSymbol(';') || token.IsWord("DISTINCT") || token.IsWord("DISTINCTROW")
			|| token.IsWord("INTO") || token.kind == SqlToken::Kind::ExecutableComment)
			return std::nullopt;
	}

	// One table
	position++;
	const std::optional<TableReference> table = JoinContextParser::ReadTableReference(tokens, position);
	if (!table)
		return std::nullopt;

	// Only ORDER BY and LIMIT may follow. They do not change which rows are read.
	if (position < tokens.size() && !tokens[position].IsSymbol(';') && !tokens[position].IsWord("ORDER")
		&& !tokens[position].IsWord("LIMIT"))
		return std::nullopt;
	const bool isCombined = std::any_of(tokens.begin() + position, tokens.end(), [](const SqlToken& token) {
		return token.IsWord("UNION") || token.IsWord("INTERSECT") || token.IsWord("EXCEPT") || token.IsWord("INTO");
	});
	if (isCombined)
		return std::nullopt;
	return WholeTable{ table->schema, table->table };
}


std::optional<RowExpectation>
Calculate(std::string_view sql, int rowLimit, std::optional<int64_t> tableRows)
{
	using Kind = RowExpectation::Kind;

	// The ceiling. A LIMIT in the statement wins over the app's row limit, and one that is not a plain number (a variable)
	// gives no ceiling at all.
	std::optional<int64_t> ceiling;
	int64_t offset = 0;
	if (const std::optional<SqlLimit::Limit> limit = SqlLimit::GetTopLevelLimit(sql)) {
		ceiling = limit->count;
		offset = limit->offset;
	} else if (rowLimit > 0 && !SqlLimit::HasTopLevelLimit(sql))
		ceiling = rowLimit;

	// No table size: only the ceiling is known, and fewer rows may well come
	const int64_t available = tableRows ? std::max<int64_t>(0, *tableRows - offset) : 0;
	if (available == 0)
		return ceiling ? std::optional(RowExpectation{ *ceiling, Kind::UpTo }) : std::nullopt;
	if (!ceiling)
		return RowExpectation{ available, Kind::About };

	// A ceiling well below the table's size will be reached. Otherwise the smaller of the two is still only an estimate,
	// because the table's row count is one.
	return *ceiling <= available / 2 ? RowExpectation{ *ceiling, Kind::Expected }
		: RowExpectation{ std::min(*ceiling, available), Kind::About };
}

} // namespace spyhop::ExpectedRows
