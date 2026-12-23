#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace spyhop {

// One piece of SQL text
struct SqlToken {
	enum class Kind {
		Word,				// keyword or unquoted name
		QuotedName,			// value is the name without its backticks
		Text,				// value is the content of the string
		Number,
		Symbol,				// one character
		ExecutableComment	// "/*!": code inside a comment that the server runs
	};

	Kind kind;
	std::string value;

	bool IsSymbol(char symbol) const;

	// Compares without regard to upper and lower case
	bool IsWord(std::string_view word) const;

	// A `quoted name`, or a word that is not reserved, so it can be a table, column or alias name
	bool IsName() const;
};

namespace SqlTokenizer {

// Cuts SQL text into words, quoted names, strings, numbers and symbols. Whitespace and ordinary comments are dropped.
std::vector<SqlToken> Tokenize(std::string_view sql);

// The content of the quoted section between two offsets (from SqlStatementSplitter::SkipQuoted), without its quotes.
// The closing quote may be missing.
std::string_view QuotedContent(std::string_view sql, size_t start, size_t end);

} // namespace SqlTokenizer

} // namespace spyhop
