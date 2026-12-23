// Ported from NameFilterTests.cs in the C# app.
#include <doctest/doctest.h>

#include <string>
#include <utility>

#include "core/model/NameFilter.h"

using namespace spyhop;

TEST_CASE("Name filter: without text every name matches")
{
	CHECK_FALSE(NameFilter().IsActive());
	for (const char* text : { "", "   " }) {
		const NameFilter filter(text);
		CHECK_FALSE(filter.IsActive());
		CHECK(filter.Matches("orders"));
		CHECK(filter.Matches(""));
	}
}

TEST_CASE("Name filter: names that contain the text match")
{
	struct Case {
		const char* name;
		const char* text;
		bool expected;
	};
	const Case cases[] = {
		{ "orders", "customers", false },
	};
	for (const Case& test : cases) {
		CAPTURE(test.text);
		CHECK(NameFilter(test.text).Matches(test.name) == test.expected);
	}
}

TEST_CASE("Name filter: letter case and blanks around the text do not matter")
{
	const std::pair<const char*, const char*> cases[] = {
		{ "Orders", "ORD" },
		{ "ORDERS", "ord" },
		{ "order_Items", "ITEMS" },
	};
	for (const auto& [name, text] : cases)
		CHECK(NameFilter(text).Matches(name));

	const NameFilter filter("  ord ");
	CHECK(filter.Text() == "ord");
	CHECK(filter.Matches("orders"));
	CHECK_FALSE(filter.Matches(""));
}

TEST_CASE("Name filter: LIKE wildcards are taken literally")
{
	CHECK(NameFilter("order_").Matches("order_items"));
	CHECK_FALSE(NameFilter("order_").Matches("orders"));
	CHECK_FALSE(NameFilter("%").Matches("orders"));
	CHECK(NameFilter("%").Matches("100%_done"));
}

TEST_CASE("Name filter: counts are described")
{
	const std::pair<int, const char*> matchCounts[] = {
		{ 0, "no matches" },
		{ 1, "1 match" },
		{ 2, "2 matches" },
		{ 37, "37 matches" },
	};
	for (const auto& [count, expected] : matchCounts)
		CHECK(NameFilter::DescribeMatchCount(count) == expected);

	struct Case {
		int shown;
		int total;
		const char* expected;
	};
	const Case itemCounts[] = {
		{ 0, 0, "0" },
		{ 664, 664, "664" },
		{ 1500, 1500, "1,500" },
		{ 3, 664, "3 of 664" },
		{ 0, 2, "0 of 2" },
		{ 12, 1500, "12 of 1,500" },
	};
	for (const Case& test : itemCounts)
		CHECK(NameFilter::DescribeItemCount(test.shown, test.total) == test.expected);
}
