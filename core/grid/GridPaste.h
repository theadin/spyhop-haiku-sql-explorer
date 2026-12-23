#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Text on its way from the clipboard into the results grid
namespace spyhop::GridPaste {

// Cuts it into rows and cells: lines are rows, tabs separate cells. One line break at the very end is ignored, because
// spreadsheets add it.
std::vector<std::vector<std::string>> Split(std::string_view text);

// The menu entry that puts the current time into a cell, or empty when the column's type does not get one. TIMESTAMP is left
// out: the server converts it from the session's time zone, so the text of a UTC time could mean another moment.
std::optional<std::string> CurrentTimeLabel(std::string_view typeName);

// "2026-01-02 03:04:05", or only the date or the time. The time is given in the JSON form of UtcTime::ToText.
std::string CurrentTimeText(std::string_view typeName, std::string_view utcTime);

} // namespace spyhop::GridPaste
