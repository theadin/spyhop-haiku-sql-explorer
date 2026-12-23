// Tests of the small text helpers in core/text.
#include <doctest/doctest.h>

#include <chrono>

#include "core/text/Ascii.h"
#include "core/text/NumberText.h"
#include "core/text/UtcTime.h"
#include "core/text/Utf8.h"

using namespace spyhop;

TEST_CASE("Text: names are ordered without regard to letter case")
{
	const Ascii::LessIgnoreCase less;
	CHECK(less("Apple", "banana"));
	CHECK_FALSE(less("ORDERS", "orders"));
	CHECK_FALSE(less("orders", "ORDERS"));
	CHECK(less("order", "orders"));
	CHECK(less("z", "ä"));
}

TEST_CASE("Text: characters are counted, not bytes")
{
	CHECK(Utf8::CountCharacters("") == 0);
	CHECK(Utf8::CountCharacters("größe") == 5);
	CHECK(Utf8::CountCharacters("日本") == 2);
}

TEST_CASE("Text: a time is written in UTC")
{
	CHECK(UtcTime::ToText(UtcTime::TimePoint(std::chrono::seconds(1767323045))) == "2026-01-02T03:04:05Z");
}

TEST_CASE("Text: a time is read back, and anything else is refused")
{
	const UtcTime::TimePoint time(std::chrono::seconds(1767323045));
	CHECK(UtcTime::FromText("2026-01-02T03:04:05Z") == time);
	CHECK(UtcTime::FromText("2026-01-02T03:04:05.1234567Z") == time);
	for (const char* text : { "", "2026-01-02", "2026-01-02T03:04:05", "2026-02-30T03:04:05Z", "2026-01-02T03:04:05+01:00",
			"2026-01-02T25:04:05Z", "2026-01-0xT03:04:05Z", "2026-01-02 03:04:05Z" }) {
		CAPTURE(text);
		CHECK_FALSE(UtcTime::FromText(text).has_value());
	}
}

TEST_CASE("Text: numbers get thousands separators")
{
	CHECK(NumberText::WithThousands(0) == "0");
	CHECK(NumberText::WithThousands(999) == "999");
	CHECK(NumberText::WithThousands(1572864) == "1,572,864");
	CHECK(NumberText::Fixed(1234.5, 2) == "1,234.50");
	CHECK(NumberText::Fixed(999.96, 1) == "1,000.0");
	CHECK(NumberText::Fixed(0.04, 1) == "0.0");
}
