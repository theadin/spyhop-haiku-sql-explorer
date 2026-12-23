#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace spyhop {

// One statement found in a script. The offsets are byte offsets in the script.
struct SqlStatement {
	// Statement text without the trailing delimiter
	std::string text;
	// First character of the statement
	size_t start = 0;
	// Just after the last character of the statement (delimiter excluded)
	size_t end = 0;
	// Just after the delimiter, or the end of the script when there is none
	size_t fullEnd = 0;
};

// The result of scanning part of a script: the complete statements, plus where scanning can resume
struct SqlScanResult {
	// Statements that were ended by the delimiter
	std::vector<SqlStatement> statements;
	// Number of bytes at the start of the text that are finished with
	size_t consumedLength = 0;
	// The delimiter in force at consumedLength
	std::string delimiterAtConsumed;
};

// Splits an SQL script into statements. Understands quoted strings, backtick names, all three comment styles and the
// client-side DELIMITER command used for stored routines.
namespace SqlStatementSplitter {

inline constexpr std::string_view kDefaultDelimiter = ";";

// Splits the whole script. Statements made only of comments or whitespace are skipped.
std::vector<SqlStatement> Split(std::string_view script);

// Scans text that may be only the first part of a big script (one chunk of a dump file). Only statements already ended
// by the delimiter are returned. The caller keeps the text after consumedLength, appends the next chunk to it and scans
// again with the returned delimiter.
SqlScanResult ScanChunk(std::string_view text, std::string_view delimiter);

// Finds the statement the caret is in. A caret in the whitespace after a statement belongs to the statement before it,
// and a caret after the last statement belongs to the last one. Empty only when there are no statements.
std::optional<SqlStatement> FindAtOffset(const std::vector<SqlStatement>& statements, size_t caretOffset);

// ---- Shared with the other SQL readers, so they all follow the same comment and quote rules ----

// True when a "-- " or "#" comment starts here (the dashes must be followed by whitespace or the end of the text)
bool IsLineCommentStart(std::string_view script, size_t offset);

// Offset of the next line feed, or the end of the script
size_t SkipToLineEnd(std::string_view script, size_t offset);

// Offset just after the closing quote of the quoted section that starts here, or the end of the script
size_t SkipQuoted(std::string_view script, size_t start, char quote);

// Offset just after the "*/" of the block comment that starts here, or the end of the script
size_t SkipBlockComment(std::string_view script, size_t start);

} // namespace SqlStatementSplitter

} // namespace spyhop
