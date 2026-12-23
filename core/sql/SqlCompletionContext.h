#pragma once

#include <cstddef>
#include <string>
#include <string_view>

// Works out where the caret is in a script, so autocomplete can order its suggestions (column names first inside a WHERE,
// keywords first at the start of a statement). It only reads the text, so it is the same for MySQL and MariaDB.
namespace spyhop::SqlCompletionContext {

// True when the next word is the first word of a statement: only whitespace and comments sit between the start of the
// statement and the end of the text. Pass the script up to (not including) the word being typed.
bool IsStatementStart(std::string_view textBeforeWord);

// The text of the statement the caret is in, without its delimiter but including the part after the caret. Empty when the
// caret is not inside a statement: right behind a delimiter, in the space between statements, or in an empty script.
std::string GetStatementText(std::string_view script, size_t caretOffset);

// True when the text ends with WHERE, AND, OR or ON followed by whitespace and a condition is about to be written. Not
// for the OR of CREATE OR REPLACE, the AND of BETWEEN 1 AND 2, or an ON without a JOIN before it.
bool IsRightAfterConditionKeyword(std::string_view textBeforeCaret);

// True when the text ends with FROM followed by whitespace and a table name is about to be written. Not for the FROM of
// EXTRACT(unit FROM date), TRIM(... FROM text) or SUBSTRING(text FROM position).
bool IsRightAfterFrom(std::string_view textBeforeCaret);

// True when the offset is inside a comment, where nothing is suggested
bool IsInsideComment(std::string_view script, size_t offset);

} // namespace spyhop::SqlCompletionContext
