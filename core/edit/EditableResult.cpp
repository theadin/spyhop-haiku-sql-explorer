#include "core/edit/EditableResult.h"

#include <algorithm>
#include <set>

#include "core/text/Ascii.h"

namespace spyhop {

namespace {

// The entry of the SELECT list that made a result column. A "*" stands for all columns that the entries before and behind
// it leave over.
const SelectItem&
ItemFor(const std::vector<SelectItem>& items, std::optional<size_t> star, size_t columnCount, size_t column)
{
	if (!star || column < *star)
		return items[column];
	const size_t firstBehindStar = columnCount - (items.size() - 1 - *star);
	return column >= firstBehindStar ? items[*star + 1 + column - firstBehindStar] : items[*star];
}

} // namespace


EditableResult
EditableResult::ReadOnly(const std::string& reason)
{
	EditableResult result;
	result.readOnlyReason = reason;
	return result;
}


EditableResult
EditableResult::Map(const SelectAnalysis& analysis, const std::string& schema, const std::vector<ResultColumn>& columns,
	const std::vector<std::string>& keyNames, const std::vector<std::string>& writableColumns)
{
	if (!analysis.IsEditable())
		return ReadOnly(*analysis.readOnlyReason);
	if (keyNames.empty())
		return ReadOnly("`" + analysis.table + "` has no primary key (or is a view)");

	// Line the SELECT list up with the result columns
	std::optional<size_t> star;
	for (size_t i = 0; i < analysis.items.size(); i++) {
		if (analysis.items[i].kind != SelectItem::Kind::Star)
			continue;
		if (star)
			return ReadOnly("the SELECT list uses * more than once");
		star = i;
	}
	if (star ? columns.size() + 1 < analysis.items.size() : columns.size() != analysis.items.size())
		return ReadOnly("the result columns could not be matched to the SELECT list");

	// A column counts only when the table really has it, and only the first time it is shown
	EditableResult result;
	result.schema = schema;
	result.table = analysis.table;
	result.targetColumns.resize(columns.size());
	std::set<std::string> shown;
	for (size_t i = 0; i < columns.size(); i++) {
		const SelectItem& item = ItemFor(analysis.items, star, columns.size(), i);
		if (item.kind == SelectItem::Kind::Expression)
			continue;
		const std::string& name = item.kind == SelectItem::Kind::Column ? item.columnName : columns[i].name;
		const auto found = std::find_if(writableColumns.begin(), writableColumns.end(),
			[&](const std::string& column) { return Ascii::EqualsIgnoreCase(column, name); });
		if (found != writableColumns.end() && shown.insert(*found).second)
			result.targetColumns[i] = *found;
	}

	// A row is found by its primary key, so all of it has to be there
	std::string missing;
	for (const std::string& keyName : keyNames) {
		const auto found = std::find_if(result.targetColumns.begin(), result.targetColumns.end(),
			[&](const std::optional<std::string>& target) { return target && Ascii::EqualsIgnoreCase(*target, keyName); });
		if (found == result.targetColumns.end())
			missing += (missing.empty() ? "" : ", ") + keyName;
		else
			result.keyIndexes.push_back(static_cast<int>(found - result.targetColumns.begin()));
	}
	if (!missing.empty())
		return ReadOnly("the result does not include the primary key (" + missing + ")");
	return result;
}


EditableResult
EditableResult::Resolve(MetadataService& metadata, const std::string& sql, const std::vector<ResultColumn>& columns,
	const std::optional<std::string>& sessionSchema)
{
	// Most statements are sorted out here, without asking the server
	const SelectAnalysis analysis = SelectAnalyzer::Analyze(sql);
	if (!analysis.IsEditable())
		return ReadOnly(*analysis.readOnlyReason);
	const std::string schema = analysis.schema ? *analysis.schema : sessionSchema.value_or("");
	if (schema.empty())
		return ReadOnly("no default schema is selected for the table name");

	try {
		return Map(analysis, schema, columns, metadata.GetPrimaryKeyColumns(schema, analysis.table),
			metadata.GetWritableColumns(schema, analysis.table));
	} catch (const std::exception& error) {
		return ReadOnly("the table's primary key could not be read (" + std::string(error.what()) + ")");
	}
}

} // namespace spyhop
