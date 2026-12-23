#pragma once

#include <string>
#include <vector>

#include "core/designer/TableDefinition.h"

// Writes the SQL that creates a table, or that turns a table into its edited copy. All functions but HasChanges throw
// DesignError for a design that no server would accept.
namespace spyhop::TableDdl {

// "`name` type NOT NULL DEFAULT ..."
std::string Column(const ColumnDefinition& column, const TableDefinition& table);

// CREATE TABLE, and then the triggers
std::vector<std::string> Create(const TableDefinition& table);

// Only what is different; nothing when nothing is. Triggers that go or change are dropped first and created last. Foreign
// keys are dropped before the main ALTER TABLE and added after it, so they are never in the way of other changes.
//
// The place of columns is always written with AFTER or FIRST, and as few columns as possible are moved.
std::vector<std::string> Alter(const TableDefinition& original, const TableDefinition& edited);

// One script of all statements. Triggers have semicolons inside, so they are put between DELIMITER lines.
std::string Script(const std::vector<std::string>& statements);

// True when there is work that would be lost. A design with errors counts as changed.
bool HasChanges(const TableDefinition& original, const TableDefinition& edited);

} // namespace spyhop::TableDdl
