#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/designer/TableDefinition.h"

namespace spyhop {

// A table while the user works on it, together with how it was at the start. What only one place needs to know is changed in
// the table directly; the functions are for changes that touch other parts too.
class TableDesign {
public:
	// A table that does not exist yet, with what the user is not asked for
	static TableDesign ForNew(TableDefinition start);
	static TableDesign ForExisting(TableDefinition table);

	TableDefinition table;

	bool IsNew() const { return !fOriginal.has_value(); }

	// True when something would be lost
	bool HasChanges() const;

	// What turns the table on the server into this one. Throws DesignError.
	std::vector<std::string> Statements() const;

	// ---- Columns, by their number ----

	// Adds one behind this one, or at the end for -1, and gives its number. It is called NEW COLUMN until the user renames it.
	int AddColumn(int behind);
	bool HasPlaceholderName(int column) const;

	// Returns why it cannot be deleted: something still uses it
	std::optional<std::string> DeleteColumn(int column);

	// The gap is the place between the columns where it goes: 0 is above the first one. Gives its new number.
	int MoveColumn(int column, int gap);

	// The indexes and foreign keys that use the column follow
	void RenameColumn(int column, const std::string& name);

	// A column of the primary key cannot be NULL
	void SetPrimaryKey(int column, bool isPrimaryKey);

	// ---- Indexes, foreign keys and triggers ----

	// These give the number of the new one. It starts with this column, unless it is -1.
	int AddIndex(int column);
	int AddForeignKey(int column);
	int AddTrigger(const std::string& timing, const std::string& event);

	// Adds the column at the end of a list, or takes it out
	static void Toggle(std::vector<IndexDefinition::Part>& parts, const std::string& column);
	static void Toggle(std::vector<std::string>& names, const std::string& column);

private:
	explicit TableDesign(TableDefinition table);

	std::string UniqueName(const std::string& base, const std::vector<std::string>& taken) const;

	std::optional<TableDefinition> fOriginal;
};

} // namespace spyhop
