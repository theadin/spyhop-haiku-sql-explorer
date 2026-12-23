#pragma once

#include <string>
#include <string_view>
#include <vector>

// The SQL words the editor colours and autocomplete offers. All lists are in upper case.
// Taken over from SqlKeywords.cs in the C# app.
namespace spyhop::SqlKeywords {

const std::vector<std::string>& Keywords();

// Column data types
const std::vector<std::string>& DataTypes();

const std::vector<std::string>& Functions();

// True for a word that cannot be used as an unquoted table, column or alias name (in any letter case). This is the
// MySQL 5.7 reserved list plus the few newer words that matter for reading a SELECT.
bool IsReserved(std::string_view word);

} // namespace spyhop::SqlKeywords
