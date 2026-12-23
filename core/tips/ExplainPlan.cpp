#include "core/tips/ExplainPlan.h"

namespace spyhop {

ExplainPlan
ExplainPlan::FromTable(const QueryTable& table)
{
	if (!table.HasColumn("select_type") || !table.HasColumn("table"))
		return { std::nullopt, "The server returned its execution plan in a format the tips cannot read." };

	std::vector<ExplainRow> rows;
	for (int row = 0; row < table.RowCount(); row++) {
		rows.push_back({ table.Text(row, "select_type"), table.Value(row, "table"), table.Text(row, "type"),
			table.Value(row, "possible_keys"), table.Value(row, "key"), table.Number(row, "rows"), table.Text(row, "Extra") });
	}
	return { std::move(rows), "" };
}

} // namespace spyhop
