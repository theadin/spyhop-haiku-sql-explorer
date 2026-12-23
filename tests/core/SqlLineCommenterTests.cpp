// Ported from SqlLineCommenterTests.cs in the C# app.
#include <doctest/doctest.h>

#include <string>

#include "core/sql/SqlLineCommenter.h"

using namespace spyhop;

namespace {

// Applies the toggle the way the editor does: add or remove a "#" at each offset, from last to first
std::string
Toggle(std::string text, size_t selectionStart, size_t selectionEnd)
{
	const SqlCommentToggle toggle = SqlLineCommenter::GetToggle(text, selectionStart, selectionEnd);
	for (size_t i = toggle.offsets.size(); i-- > 0;) {
		if (toggle.uncomment)
			text.erase(toggle.offsets[i], 1);
		else
			text.insert(toggle.offsets[i], "#");
	}
	return text;
}

const std::string kThreeLines = "SELECT 1;\nSELECT 2;\nSELECT 3;";
const size_t kThirdLineStart = 20;

} // namespace


TEST_CASE("Commenter: without a selection only the caret line is commented")
{
	CHECK(Toggle(kThreeLines, 13, 13) == "SELECT 1;\n#SELECT 2;\nSELECT 3;");
	CHECK(Toggle("SELECT 1;\nSELECT 2;", 10, 10) == "SELECT 1;\n#SELECT 2;");
	CHECK(Toggle("SELECT 1;\nSELECT 2;", 19, 19) == "SELECT 1;\n#SELECT 2;");
}

TEST_CASE("Commenter: the hash is added at the very start, before leading whitespace")
{
	CHECK(Toggle("    SELECT 1;", 6, 6) == "#    SELECT 1;");
}

TEST_CASE("Commenter: a selection comments every line it touches")
{
	CHECK(Toggle(kThreeLines, 3, kThreeLines.size() - 3) == "#SELECT 1;\n#SELECT 2;\n#SELECT 3;");
	CHECK(Toggle(kThreeLines, 0, kThirdLineStart + 1) == "#SELECT 1;\n#SELECT 2;\n#SELECT 3;");
}

TEST_CASE("Commenter: a selection ending at the start of a line does not comment that line")
{
	CHECK(Toggle(kThreeLines, 0, kThirdLineStart) == "#SELECT 1;\n#SELECT 2;\nSELECT 3;");
}

TEST_CASE("Commenter: the two ends of the selection may be given in either order")
{
	CHECK(Toggle(kThreeLines, 0, kThreeLines.size()) == Toggle(kThreeLines, kThreeLines.size(), 0));
}

TEST_CASE("Commenter: a CRLF line break is a single break")
{
	const std::string text = "SELECT 1;\r\nSELECT 2;\r\nSELECT 3;";
	CHECK(Toggle(text, 3, text.size() - 3) == "#SELECT 1;\r\n#SELECT 2;\r\n#SELECT 3;");
}

TEST_CASE("Commenter: commented lines are uncommented")
{
	CHECK(Toggle("SELECT 1;\n#SELECT 2;\nSELECT 3;", 13, 13) == kThreeLines);

	const std::string allCommented = "#SELECT 1;\n#SELECT 2;\n#SELECT 3;";
	CHECK(Toggle(allCommented, 0, allCommented.size()) == kThreeLines);
}

TEST_CASE("Commenter: only the leading hash is removed, not a second one")
{
	CHECK(Toggle("##SELECT 1;", 5, 5) == "#SELECT 1;");
}

TEST_CASE("Commenter: a mix of commented and uncommented lines comments them all")
{
	CHECK(Toggle("#SELECT 1;\nSELECT 2;", 0, 20) == "##SELECT 1;\n#SELECT 2;");
}

TEST_CASE("Commenter: toggling twice restores the original text")
{
	const std::string commented = Toggle(kThreeLines, 0, kThreeLines.size());
	CHECK(commented == "#SELECT 1;\n#SELECT 2;\n#SELECT 3;");
	CHECK(Toggle(commented, 0, commented.size()) == kThreeLines);
}

TEST_CASE("Commenter: blank lines")
{
	// A caret on a blank line comments it
	CHECK(Toggle("SELECT 1;\n\nSELECT 3;", 10, 10) == "SELECT 1;\n#\nSELECT 3;");

	// A blank line does not stop a block of commented lines from being uncommented
	CHECK(Toggle("#SELECT 1;\n\n#SELECT 3;", 0, 22) == "SELECT 1;\n\nSELECT 3;");
}
