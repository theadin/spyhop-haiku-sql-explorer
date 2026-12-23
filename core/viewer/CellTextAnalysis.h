#pragma once

#include <chrono>
#include <optional>
#include <string_view>

#include "core/viewer/CsvText.h"
#include "core/viewer/JsonText.h"
#include "core/viewer/ValueDecoder.h"

namespace spyhop {

// Everything the text of a cell can be, for the pages of the window that shows it. All the slow work is in Analyze, so it
// can run on another thread.
struct CellTextAnalysis {
	FormattedText json;
	FormattedText xml;
	std::optional<CsvTable> csv;
	std::optional<DecodedValue> decoded;

	// A quick look at the start of the text: whether the work is worth starting before the user asks for it
	static bool MightBeSomething(std::string_view text);

	static CellTextAnalysis Analyze(std::string_view text, std::chrono::sys_seconds now);
};

} // namespace spyhop
