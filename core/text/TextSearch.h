#pragma once

#include <regex.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace spyhop {

// Looks for a text in other texts, for the find bars of the results and of the editor. Without "match case" the letters
// A to Z match in both cases; other letters always match as they are.
//
// Regular expressions are those of the system's C library. Unlike std::regex it cannot use up the stack, and its time grows
// with the square of the text at worst. The usual shorthands (\d \w \s \b, (?:...) and lazy repeats) are translated for it.
// A "." stands for one byte, so a letter outside ASCII needs ".+".
class TextSearch {
public:
	struct Options {
		bool matchCase = false;
		bool wholeWord = false;
		bool isRegex = false;

		bool operator==(const Options&) const = default;
	};

	struct Match {
		size_t start = 0;
		size_t length = 0;

		bool operator==(const Match&) const = default;
	};

	// With isMultiline, "^" and "$" of a regular expression also stand for the start and end of a line
	TextSearch(const std::string& text, const Options& options, bool isMultiline = false);

	// False when there is nothing to look for, or the regular expression is not valid
	bool IsActive() const { return !fText.empty() && !fError; }
	const std::optional<std::string>& Error() const { return fError; }

	// The first place at or behind an offset
	std::optional<Match> Find(std::string_view text, size_t from = 0) const;

private:
	const std::string fText;
	const Options fOptions;
	std::optional<std::string> fError;
	std::shared_ptr<regex_t> fRegex;
};

} // namespace spyhop
