// Tests of finding text in a result, and of the filter for its columns
#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "core/grid/ColumnFilter.h"
#include "core/grid/GridFind.h"
#include "core/text/TextFind.h"

using namespace spyhop;

namespace {

using Options = TextSearch::Options;
constexpr Options kCase{ true, false, false };
constexpr Options kWord{ false, true, false };
constexpr Options kRegex{ false, false, true };
constexpr Options kWordRegex{ false, true, true };


// All matches as "start+length"
std::string
FindAll(const std::string& wanted, const std::string& text, const Options& options = {}, bool isMultiline = false)
{
	const TextSearch search(wanted, options, isMultiline);
	if (search.Error())
		return *search.Error();
	std::string result;
	size_t from = 0;
	while (const std::optional<TextSearch::Match> match = search.Find(text, from)) {
		result += (result.empty() ? "" : " ") + std::to_string(match->start) + "+" + std::to_string(match->length);
		from = match->start + std::max<size_t>(1, match->length);
	}
	return result;
}


// ---- The grid ----

using Value = std::optional<std::string>;


// A small result with a find on it. "an" is in the cells (0,1) (1,2) (2,1) (2,2) (4,1).
struct Fixture {
	std::vector<ResultColumn> columns{ { "id", "INT", ValueKind::Number }, { "name", "VARCHAR", ValueKind::Text },
		{ "city", "VARCHAR", ValueKind::Text } };
	std::vector<std::vector<Value>> rows{ { "1", "Anna", "Berlin" }, { "2", "Bob", "Milan" }, { "3", "Dan", "Hanoi" },
		{ "4", "Eve", std::nullopt }, { "5", "Ivan", "Oslo" } };
	std::vector<int> order;
	std::vector<int> shown{ 0, 1, 2 };
	GridFind find;
	int moveCount = 0;

	explicit Fixture(const std::string& text = "", const std::optional<GridCell>& start = std::nullopt)
	{
		find.onMoved = [this] { moveCount++; };
		Update();
		find.Open(start);
		find.SetText(text);
	}

	void Update(int firstChangedRow = 0)
	{
		const auto idOf = [this](int row) { return order.empty() ? row : order[row]; };
		find.Update({ static_cast<int>(rows.size()), idOf,
			[this, idOf](int row, int column) { return CellValue(rows[idOf(row)][column]); }, shown, columns }, firstChangedRow);
	}

	// "1,2 (2 of 5)"
	std::string State() const
	{
		const std::optional<GridCell> current = find.Current();
		return (current ? std::to_string(current->row) + "," + std::to_string(current->column) : "none") + " ("
			+ find.StatusText() + ")";
	}
};

} // namespace


TEST_CASE("Search: plain text, with or without case and whole words")
{
	CHECK(FindAll("an", "Anna can plan") == "0+2 6+2 11+2");
	CHECK(FindAll("an", "Anna can plan", kCase) == "6+2 11+2");
	CHECK(FindAll("plan", "plan, plans, a plan", kWord) == "0+4 15+4");
	CHECK(FindAll("12", "12 121 (12)", kWord) == "0+2 8+2");
	CHECK(FindAll("a.b", "a.b axb") == "0+3");
	CHECK(FindAll("", "abc").empty());
	CHECK(FindAll("b\nc", "a\nb\nc") == "2+3");

	// Letters outside ASCII belong to words
	CHECK(FindAll("caf", "café caf", kWord) == "6+3");
	CHECK_FALSE(TextSearch("", {}).IsActive());
}


TEST_CASE("Search: regular expressions as people write them")
{
	CHECK(FindAll("^a", "Ada a", kRegex) == "0+1");
	CHECK(FindAll("an$", "an Milan", kRegex) == "6+2");
	CHECK(FindAll("\\d{2,}", "1 22 333", kRegex) == "2+2 5+3");
	CHECK(FindAll("[\\d.]+", "v1.25 x", kRegex) == "1+4");
	CHECK(FindAll("[^\\d\\s]+", "12 ab 3", kRegex) == "3+2");
	CHECK(FindAll("(?:ab)+c", "ababc", kRegex) == "0+5");
	CHECK(FindAll("a+?b", "aab", kRegex) == "0+3");
	CHECK(FindAll("(\\w)\\1", "hello", kRegex) == "2+2");
	CHECK(FindAll("(?:x)?(\\w)\\1", "hello", kRegex) == "2+2");
	CHECK(FindAll("(l)\\1", "ll all", kWordRegex) == "0+2");
	CHECK(FindAll("hop+er", "Hopper hoppers", kWordRegex) == "0+6");
	CHECK(FindAll("\\bcat\\b", "cat concat", kRegex) == "0+3");
	CHECK(FindAll("a\\tb|\\x41C", "a\tb AC", kRegex) == "0+3 4+2");
	CHECK(FindAll("[\\]x]", "a]x", kRegex) == "1+1 2+1");
	CHECK(FindAll("[a\\-z]", "a-mz", kRegex) == "0+1 1+1 3+1");
	CHECK(FindAll("[\\^]", "a^", kRegex) == "1+1");
	CHECK(FindAll("[\\\\/]", "a\\b/", kRegex) == "1+1 3+1");
	CHECK(FindAll("caf[eé]", "cafe café", kRegex) == "0+4 5+5");
	CHECK(FindAll("(?:\\u00e9)+", "éé", kRegex) == "0+4");
	CHECK(FindAll("\\<b\\>", "a <b>", kRegex) == "2+3");

	// Lines
	CHECK(FindAll("^b.*$", "a\nbc\nbd", kRegex, true) == "2+2 5+2");
	CHECK(FindAll("^b", "a\nbc", kRegex).empty());
	for (const char* pattern : { "(ada", "[an", "a\\", "(?=x)", "[é-ü", "\\2(a)", "\\q", "[^é]" }) {
		CAPTURE(pattern);
		CHECK(FindAll(pattern, "ada", kRegex) == "Invalid regular expression");
	}

	// A pattern that takes other libraries for ever
	CHECK(FindAll("(a+)+$", std::string(3000, 'a') + "b", kRegex).empty());
}


TEST_CASE("Find: the first match from the start cell is the current one, and stepping goes around")
{
	Fixture fixture("an");
	CHECK(fixture.State() == "0,1 (1 of 5)");
	CHECK(fixture.find.IsMatch({ 2, 2 }));
	CHECK_FALSE(fixture.find.IsMatch({ 2, 0 }));
	std::string path;
	for (int i = 0; i < 5; i++) {
		fixture.find.Step(true);
		path += fixture.State() + " ";
	}
	CHECK(path == "1,2 (2 of 5) 2,1 (3 of 5) 2,2 (4 of 5) 4,1 (5 of 5) 0,1 (1 of 5) ");
	fixture.find.Step(false);
	CHECK(fixture.State() == "4,1 (5 of 5)");
	CHECK(Fixture("an", GridCell{ 2, 0 }).State() == "2,1 (3 of 5)");

	// Every step is announced, also to the same cell
	Fixture single("Ivan");
	single.moveCount = 0;
	single.find.Step(true);
	CHECK(single.moveCount == 1);
	CHECK(single.State() == "4,1 (1 of 1)");
}


TEST_CASE("Find: typing more goes on from the current match, and closing keeps the text")
{
	Fixture fixture("an");
	fixture.find.Step(true);
	fixture.find.SetText("ano");
	CHECK(fixture.State() == "2,2 (1 of 1)");
	fixture.find.SetText("an");
	fixture.find.Open(GridCell{ 4, 0 });
	CHECK(fixture.State() == "2,2 (4 of 5)");
	fixture.find.Close();
	CHECK(fixture.State() == "none ()");
	CHECK(fixture.find.Matches().empty());
	CHECK(fixture.find.Text() == "an");
	fixture.find.Open(GridCell{ 3, 0 });
	CHECK(fixture.State() == "4,1 (5 of 5)");
}


TEST_CASE("Find: options, errors and values that never match")
{
	Fixture fixture("AN");
	fixture.find.SetOptions(kCase);
	CHECK(fixture.State() == "none (No results)");
	fixture.find.SetOptions(kWord);
	fixture.find.SetText("dan");
	CHECK(fixture.State() == "2,1 (1 of 1)");
	fixture.find.SetOptions(kRegex);
	fixture.find.SetText("an$");
	CHECK(fixture.find.Matches().size() == 3);
	fixture.find.SetText("[an");
	CHECK(fixture.find.HasError());
	CHECK(fixture.State() == "none (Invalid regular expression)");
	fixture.find.SetOptions({});
	CHECK_FALSE(fixture.find.HasError());
	fixture.find.SetText("null");
	CHECK(fixture.State() == "none (No results)");

	// Bytes are no text
	fixture.columns[1].kind = ValueKind::Binary;
	fixture.find.SetText("an");
	fixture.Update();
	CHECK(fixture.find.Matches().size() == 2);
}


TEST_CASE("Find: hidden columns, sorting and edits are followed")
{
	Fixture fixture("an");
	fixture.find.Step(true);

	// The row moves, and the current match with it
	fixture.order = { 4, 3, 2, 1, 0 };
	fixture.moveCount = 0;
	fixture.Update();
	CHECK(fixture.State() == "3,2 (4 of 5)");
	CHECK(fixture.moveCount == 1);
	fixture.order.clear();
	fixture.Update();

	// The current match is edited away: the next one follows from there
	fixture.rows[1][2] = "Rome";
	fixture.Update();
	CHECK(fixture.State() == "none (4 matches)");
	fixture.find.Step(true);
	CHECK(fixture.State() == "2,1 (2 of 4)");
	fixture.shown = { 0, 2 };
	fixture.Update();
	CHECK(fixture.find.Matches() == std::vector<GridCell>{ { 2, 2 } });
}


TEST_CASE("Find: rows that arrive are added without moving the current match")
{
	Fixture fixture("an");
	fixture.moveCount = 0;
	fixture.rows.push_back({ "6", "Jan", "Gdansk" });
	fixture.Update(5);
	CHECK(fixture.State() == "0,1 (1 of 7)");
	CHECK(fixture.moveCount == 0);

	// A huge number of matches is cut off
	fixture.rows.assign(GridFind::kMaxMatchCount + 10, { "1", "an", "" });
	fixture.Update();
	CHECK(fixture.State() == "0,1 (1 of 100,000+)");
}


TEST_CASE("Columns: the parts of the text")
{
	const auto terms = [](const std::string& text) {
		ColumnFilter filter;
		filter.SetText(text);
		std::string result;
		for (const std::string& term : filter.Terms())
			result += term + "|";
		return result;
	};
	CHECK(terms("id,name") == "id|name|");
	CHECK(terms(" id ,, name , ") == "id|name|");
	CHECK(terms("id\tname") == "id|name|");
	CHECK(terms("id, ID, Id") == "id|");
	CHECK(terms(" , ,, ").empty());

	const auto matches = [](const std::string& name, const std::string& text) {
		ColumnFilter filter;
		filter.SetText(text);
		return filter.Matches(name);
	};
	CHECK(matches("customer_id", "_ID"));
	CHECK(matches("CustomerName", "name"));
	CHECK(matches("customer_id", "order, id"));
	CHECK(matches("price%", "%"));
	CHECK(matches("anything", " "));
	CHECK_FALSE(matches("customer_id", "order date"));
	CHECK_FALSE(matches("price", "pr*"));
}


TEST_CASE("Columns: only the matching ones are shown, or they are walked through")
{
	std::vector<ResultColumn> columns;
	for (const char* name : { "id", "customer_name", "order_date", "customer_id", "total" })
		columns.push_back({ name, "INT", ValueKind::Number });
	ColumnFilter filter(columns);
	CHECK(filter.StatusText().empty());
	CHECK_FALSE(filter.ShownColumns());
	filter.SetText("customer, id");
	CHECK(filter.ShownColumns() == std::vector<int>{ 0, 1, 3 });
	CHECK(filter.StatusText() == "3 of 5 columns");
	CHECK_FALSE(filter.CanStep());
	filter.SetText("a");
	CHECK(filter.StatusText() == "3 of 5 columns");
	filter.SetText("nothing");
	CHECK(filter.ShownColumns()->empty());
	CHECK(filter.StatusText() == "No columns match");

	// All columns stay
	filter.SetOnlyMatching(false);
	CHECK(filter.StatusText() == "No matches");
	filter.SetText("customer, id");
	CHECK_FALSE(filter.ShownColumns());
	CHECK(filter.IsHighlighted(1));
	CHECK_FALSE(filter.IsHighlighted(2));
	CHECK(filter.StatusText() == "1 of 3");
	filter.Step(true);
	CHECK(filter.Current() == 1);
	filter.Step(false);
	filter.Step(false);
	CHECK(filter.Current() == 3);
	CHECK(filter.StatusText() == "3 of 3");
	filter.Step(true);
	CHECK(filter.Current() == 0);
	filter.SetText("");
	CHECK(filter.Current() == -1);
	CHECK_FALSE(filter.IsHighlighted(0));
}


TEST_CASE("Text: matches in a script are walked through from the caret")
{
	const std::string text = "select a\nSELECT b\nselected";
	TextFind find;
	find.SetText("select");
	find.Search(text, 3);
	CHECK(find.StatusText() == "2 of 3");
	CHECK(find.Current() == TextSearch::Match{ 9, 6 });
	find.Step(true);
	find.Step(true);
	CHECK(find.StatusText() == "1 of 3");
	find.Step(false);
	CHECK(find.StatusText() == "3 of 3");
	find.Search(text, text.size());
	CHECK(find.StatusText() == "1 of 3");

	// Lines, places without text, and errors
	find.SetOptions({ true, false, true });
	find.SetText("^select");
	find.Search(text, 0);
	CHECK(find.Matches().size() == 2);
	find.SetText("x*");
	find.Search(text, 0);
	CHECK(find.StatusText() == "No results");
	find.SetText("(");
	find.Search(text, 0);
	CHECK(find.HasError());
	CHECK(find.StatusText() == "Invalid regular expression");
	find.SetText("");
	find.Search(text, 0);
	CHECK(find.StatusText().empty());
}
