#include "core/text/UtcTime.h"

#include <charconv>
#include <cstdio>

namespace spyhop::UtcTime {

namespace {

// The digits at a fixed place in the text, or -1 when there is anything else
int
ReadDigits(std::string_view text, size_t start, size_t length)
{
	const std::string_view digits = text.substr(start, length);
	if (digits.find_first_not_of("0123456789") != std::string_view::npos)
		return -1;
	int number = -1;
	std::from_chars(digits.data(), digits.data() + digits.size(), number);
	return number;
}

} // namespace


std::string
ToText(TimePoint time)
{
	std::string text = ToDateTimeText(std::chrono::floor<std::chrono::seconds>(time));
	text[10] = 'T';
	return text + 'Z';
}


std::string
ToDateTimeText(std::chrono::sys_seconds time)
{
	const auto day = std::chrono::floor<std::chrono::days>(time);
	const std::chrono::year_month_day date(day);
	const std::chrono::hh_mm_ss clock(time - day);

	char text[64];
	std::snprintf(text, sizeof(text), "%04d-%02u-%02u %02d:%02d:%02d", static_cast<int>(date.year()),
		static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()), static_cast<int>(clock.hours().count()),
		static_cast<int>(clock.minutes().count()), static_cast<int>(clock.seconds().count()));
	return text;
}


std::optional<TimePoint>
FromText(std::string_view text)
{
	// The separators must be in their places, and the time must be in UTC
	if (text.size() < 20 || text[4] != '-' || text[7] != '-' || text[10] != 'T' || text[13] != ':' || text[16] != ':'
		|| text.back() != 'Z' || (text[19] != 'Z' && text[19] != '.'))
		return std::nullopt;

	const int year = ReadDigits(text, 0, 4);
	const int month = ReadDigits(text, 5, 2);
	const int day = ReadDigits(text, 8, 2);
	const int hour = ReadDigits(text, 11, 2);
	const int minute = ReadDigits(text, 14, 2);
	const int second = ReadDigits(text, 17, 2);
	if (year < 0 || month < 0 || day < 0 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60)
		return std::nullopt;

	const std::chrono::year_month_day date{ std::chrono::year(year), std::chrono::month(month), std::chrono::day(day) };
	if (!date.ok())
		return std::nullopt;
	return std::chrono::sys_days(date) + std::chrono::hours(hour) + std::chrono::minutes(minute) + std::chrono::seconds(second);
}

} // namespace spyhop::UtcTime
