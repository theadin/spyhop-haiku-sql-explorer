#pragma once

#include <string_view>
#include <vector>

#include "core/sql/JoinContextParser.h"

// Finds every table a text names, whichever schema it is written with. Autocomplete uses it to offer the columns of
// tables outside the default schema. Quotes and comments are skipped; subqueries are looked into like any other part.
namespace spyhop::ScriptTableReferences {

// The tables in order of appearance (a table named twice is listed twice)
std::vector<TableReference> Find(std::string_view text);

} // namespace spyhop::ScriptTableReferences
