#pragma once

#include <string>
#include <string_view>

namespace spyhop {

// The filter box of the navigator: shows the names that contain a text, in any letter case. The text is taken literally,
// so "%" and "_" are not wildcards, and blanks around it are ignored.
class NameFilter {
public:
	NameFilter() = default;
	explicit NameFilter(std::string_view text);

	const std::string& Text() const { return fText; }

	// False when there is nothing to look for, and every name matches
	bool IsActive() const { return !fText.empty(); }
	bool Matches(std::string_view name) const;

	// For a schema while filtering: "no matches", "1 match" or "37 matches"
	static std::string DescribeMatchCount(int count);

	// For a folder: the number of items in it ("664"), or how many of them the filter shows ("3 of 664")
	static std::string DescribeItemCount(int shown, int total);

private:
	std::string fText;
};

} // namespace spyhop
