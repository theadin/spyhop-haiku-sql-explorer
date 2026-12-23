#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/db/QueryRunMonitor.h"

// Turns the state of a running statement into the status line and the position of the progress bar, for example
// "Receiving rows…  12,400 of about 50,000  •  38.2 MB  •  1,150 rows/s, 3.4 MB/s  •  00:11 elapsed  •  about 00:33 left"
namespace spyhop {

struct QueryProgress {
	std::string text;
	// 0 to 100; empty when no total is known
	std::optional<double> percent;
};

namespace QueryProgressText {

// With more than one statement the line starts with "Statement 2 of 5"
QueryProgress Format(const QueryRunSnapshot& snapshot, int statementNumber = 1, int statementCount = 1);

// "mm:ss", or "h:mm:ss" from one hour on
std::string FormatDuration(Seconds duration);

// "512 B", "640 KB", "38.2 MB" or "1.25 GB"
std::string FormatSize(uint64_t bytes);

} // namespace QueryProgressText

} // namespace spyhop
