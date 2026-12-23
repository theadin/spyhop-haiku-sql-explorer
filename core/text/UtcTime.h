#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace spyhop::UtcTime {

using TimePoint = std::chrono::system_clock::time_point;

// "2026-01-02T03:04:05Z", the form used in the JSON files
std::string ToText(TimePoint time);

// Reads that form back; a fraction of a second is ignored. Empty when the text is something else.
std::optional<TimePoint> FromText(std::string_view text);

} // namespace spyhop::UtcTime
