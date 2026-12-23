// Tests of the snippets and their file
#include <doctest/doctest.h>

#include <fstream>
#include <string>

#include "core/store/SnippetLibrary.h"
#include "tests/core/TempFolder.h"

using namespace spyhop;

namespace {

// "b a c"
std::string
NamesOf(const std::vector<Snippet>& snippets)
{
	std::string names;
	for (const Snippet& snippet : snippets)
		names += (names.empty() ? "" : " ") + snippet.name;
	return names;
}


void
Add(SnippetLibrary& library, const std::string& name, const std::string& tag, const std::string& content)
{
	Snippet snippet{ "", name, tag, content };
	CHECK(library.Save(snippet));
	CHECK_FALSE(snippet.id.empty());
}

} // namespace


TEST_CASE("Snippets: added, changed, removed, and read again")
{
	const TempFolder folder;
	SnippetLibrary library(folder.Path());
	CHECK(library.All().empty());
	int changeCount = 0;
	library.AddListener(&changeCount, [&] { changeCount++; });

	Add(library, "beta", "Reports", "SELECT 2");
	Add(library, "Alpha", "", "SELECT 'ü'\n");
	Add(library, "gamma", "reports", "SELECT 3");
	CHECK(NamesOf(library.All()) == "Alpha beta gamma");
	CHECK(changeCount == 3);

	Snippet changed = library.All()[1];
	changed.name = "Zeta";
	CHECK(library.Save(changed));
	CHECK(NamesOf(library.All()) == "Alpha gamma Zeta");
	CHECK(library.Remove(library.All()[1].id));
	CHECK(library.Remove("unknown"));
	CHECK(changeCount == 5);
	library.RemoveListener(&changeCount);

	SnippetLibrary again(folder.Path());
	CHECK(again.All() == library.All());
	CHECK(again.All()[0].content == "SELECT 'ü'\n");
}

TEST_CASE("Snippets: the search looks for plain text in the name and the content, and for a tag")
{
	const TempFolder folder;
	SnippetLibrary library(folder.Path());
	Add(library, "Orders today", "Shop", "SELECT * FROM orders");
	Add(library, "Percent", "shop ", "SELECT '100%'");
	Add(library, "Users", "Admin", "SELECT user FROM mysql.user");

	CHECK(NamesOf(library.Find("", "")) == "Orders today Percent Users");
	CHECK(NamesOf(library.Find(" ORDERS ", "")) == "Orders today");
	CHECK(NamesOf(library.Find("%", "")) == "Percent");
	CHECK(NamesOf(library.Find("_", "")) == "");
	CHECK(NamesOf(library.Find("select", "SHOP")) == "Orders today Percent");
	CHECK(library.Tags() == std::vector<std::string>{ "Admin", "Shop" });
}

TEST_CASE("Snippets: a damaged file gives an empty list, and a damaged entry is skipped")
{
	const TempFolder folder;
	const auto write = [&](const std::string& text) { std::ofstream(folder.Path() / "snippets.json") << text; };
	for (const char* text : { "", "{", "{}", "7" }) {
		write(text);
		CHECK(SnippetLibrary(folder.Path()).All().empty());
	}
	write(R"([ 7, null, { "Name": 5 }, { "Name": "a", "Content": "SELECT 1" } ])");
	const SnippetLibrary library(folder.Path());
	REQUIRE(NamesOf(library.All()) == "a");
	CHECK_FALSE(library.All()[0].id.empty());
}

TEST_CASE("Snippets: the preview is the first line that is not blank")
{
	CHECK(Snippet{ "", "", "", "\n\n  SELECT 1  \nFROM t" }.Preview() == "SELECT 1");
	CHECK(Snippet{ "", "", "", "  " }.Preview() == "");
	CHECK(Snippet{ "", "", "", std::string(150, 'x') }.Preview() == std::string(100, 'x') + "…");
}
