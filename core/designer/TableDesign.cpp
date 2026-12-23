#include "core/designer/TableDesign.h"

#include <algorithm>

#include "core/designer/TableDdl.h"
#include "core/designer/TriggerStatement.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

constexpr std::string_view kPlaceholderName = "NEW COLUMN";

// The servers allow names of 64 characters
constexpr size_t kMaxNameLength = 64;


template<typename Item>
std::vector<std::string>
NamesOf(const std::vector<Item>& items)
{
	std::vector<std::string> names;
	for (const Item& item : items)
		names.push_back(item.name);
	return names;
}


bool
Contains(const std::vector<std::string>& names, const std::string& name)
{
	return std::any_of(names.begin(), names.end(),
		[&](const std::string& other) { return Ascii::EqualsIgnoreCase(other, name); });
}

} // namespace


TableDesign::TableDesign(TableDefinition table)
	:
	table(std::move(table))
{
}


TableDesign
TableDesign::ForNew(TableDefinition start)
{
	return TableDesign(std::move(start));
}


TableDesign
TableDesign::ForExisting(TableDefinition table)
{
	TableDesign design(std::move(table));
	design.fOriginal = design.table;
	return design;
}


bool
TableDesign::HasChanges() const
{
	if (fOriginal)
		return TableDdl::HasChanges(*fOriginal, table);

	// Nothing of a new table is on the server
	return !Ascii::Trim(table.name).empty() || !Ascii::Trim(table.comment).empty() || !table.columns.empty()
		|| !table.indexes.empty() || !table.foreignKeys.empty() || !table.triggers.empty();
}


std::vector<std::string>
TableDesign::Statements() const
{
	return fOriginal ? TableDdl::Alter(*fOriginal, table) : TableDdl::Create(table);
}


// #pragma mark - Columns


int
TableDesign::AddColumn(int behind)
{
	// NEW COLUMN, NEW COLUMN 1, NEW COLUMN 2...
	const std::vector<std::string> taken = NamesOf(table.columns);
	ColumnDefinition column;
	column.name = kPlaceholderName;
	for (int number = 1; Contains(taken, column.name); number++)
		column.name = std::string(kPlaceholderName) + " " + std::to_string(number);

	const int place = behind < 0 ? static_cast<int>(table.columns.size()) : behind + 1;
	table.columns.insert(table.columns.begin() + place, column);
	return place;
}


bool
TableDesign::HasPlaceholderName(int column) const
{
	const std::string_view name = table.columns[column].name;
	if (table.columns[column].originalName || !name.starts_with(kPlaceholderName))
		return false;
	std::string_view number = name.substr(kPlaceholderName.size());
	if (number.empty())
		return true;
	number.remove_prefix(1);
	return name[kPlaceholderName.size()] == ' ' && !number.empty() && std::all_of(number.begin(), number.end(), Ascii::IsDigit);
}


std::optional<std::string>
TableDesign::DeleteColumn(int column)
{
	const std::string name = table.columns[column].name;
	std::string users;
	for (const IndexDefinition& index : table.indexes) {
		if (std::any_of(index.parts.begin(), index.parts.end(),
				[&](const IndexDefinition::Part& part) { return Ascii::EqualsIgnoreCase(part.column, name); })) {
			users += "\n  • index \"" + index.name + "\"";
		}
	}
	for (const ForeignKeyDefinition& key : table.foreignKeys) {
		if (Contains(key.columns, name))
			users += "\n  • foreign key \"" + key.name + "\"";
	}
	if (!users.empty()) {
		return "The column \"" + name + "\" cannot be deleted because it is used by:\n" + users
			+ "\n\nTake the column out of them, or delete them, and then delete the column.";
	}
	table.columns.erase(table.columns.begin() + column);
	return std::nullopt;
}


int
TableDesign::MoveColumn(int column, int gap)
{
	// Without the column the later places are one lower
	const auto start = table.columns.begin();
	gap = std::clamp(gap, 0, static_cast<int>(table.columns.size()));
	if (gap > column + 1) {
		std::rotate(start + column, start + column + 1, start + gap);
		return gap - 1;
	}
	if (gap < column) {
		std::rotate(start + gap, start + column, start + column + 1);
		return gap;
	}
	return column;
}


void
TableDesign::RenameColumn(int column, const std::string& name)
{
	const std::string oldName = table.columns[column].name;
	table.columns[column].name = name;
	if (Ascii::Trim(oldName).empty() || Ascii::Trim(name).empty())
		return;
	const auto follow = [&](std::string& user) {
		if (Ascii::EqualsIgnoreCase(user, oldName))
			user = name;
	};
	for (IndexDefinition& index : table.indexes) {
		for (IndexDefinition::Part& part : index.parts)
			follow(part.column);
	}
	for (ForeignKeyDefinition& key : table.foreignKeys) {
		for (std::string& user : key.columns)
			follow(user);

		// A key that points at its own table
		const bool isOwnSchema = key.referencedSchema.empty() || Ascii::EqualsIgnoreCase(key.referencedSchema, table.schema);
		if (isOwnSchema && Ascii::EqualsIgnoreCase(key.referencedTable, fOriginal ? fOriginal->name : table.name)) {
			for (std::string& user : key.referencedColumns)
				follow(user);
		}
	}
}


void
TableDesign::SetPrimaryKey(int column, bool isPrimaryKey)
{
	table.columns[column].isPrimaryKey = isPrimaryKey;
	if (isPrimaryKey)
		table.columns[column].isNotNull = true;
}


// #pragma mark - Indexes, foreign keys and triggers


std::string
TableDesign::UniqueName(const std::string& base, const std::vector<std::string>& taken) const
{
	std::string name = base.substr(0, kMaxNameLength - 4);
	const std::string start = name;
	for (int number = 1; Contains(taken, name); number++)
		name = start + "_" + std::to_string(number);
	return name;
}


int
TableDesign::AddIndex(int column)
{
	IndexDefinition index;
	std::vector<std::string> taken = NamesOf(table.indexes);
	taken.insert(taken.end(), table.expressionIndexes.begin(), table.expressionIndexes.end());
	index.name = UniqueName(column < 0 || HasPlaceholderName(column) ? "idx" : "idx_" + table.columns[column].name, taken);
	if (column >= 0)
		index.parts.push_back({ table.columns[column].name });
	table.indexes.push_back(index);
	return static_cast<int>(table.indexes.size()) - 1;
}


int
TableDesign::AddForeignKey(int column)
{
	ForeignKeyDefinition key;
	key.name = UniqueName("fk_" + table.name, NamesOf(table.foreignKeys));
	if (column >= 0)
		key.columns.push_back(table.columns[column].name);
	key.referencedColumns.push_back("id");
	table.foreignKeys.push_back(key);
	return static_cast<int>(table.foreignKeys.size()) - 1;
}


int
TableDesign::AddTrigger(const std::string& timing, const std::string& event)
{
	// The statement gets the final name of the table when it is run
	std::vector<std::string> taken;
	for (const TriggerDefinition& trigger : table.triggers)
		taken.push_back(trigger.Name());
	table.triggers.push_back({ std::nullopt,
		TriggerStatement::Template(table.schema, table.name.empty() ? "new_table" : table.name, timing, event, taken) });
	return static_cast<int>(table.triggers.size()) - 1;
}


void
TableDesign::Toggle(std::vector<IndexDefinition::Part>& parts, const std::string& column)
{
	if (std::erase_if(parts, [&](const IndexDefinition::Part& part) { return Ascii::EqualsIgnoreCase(part.column, column); }) == 0)
		parts.push_back({ column });
}


void
TableDesign::Toggle(std::vector<std::string>& names, const std::string& column)
{
	if (std::erase_if(names, [&](const std::string& name) { return Ascii::EqualsIgnoreCase(name, column); }) == 0)
		names.push_back(column);
}

} // namespace spyhop
