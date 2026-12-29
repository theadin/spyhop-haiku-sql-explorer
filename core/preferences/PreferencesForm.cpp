#include "core/preferences/PreferencesForm.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <string_view>

#include "core/admin/StatusHistory.h"
#include "core/text/Ascii.h"
#include "core/text/NumberText.h"

namespace spyhop {

namespace {

constexpr double kMinFontSize = 8;
constexpr double kMaxFontSize = 40;


// A whole number. One that is too long for the type becomes the largest or smallest one, so the check of the range finds it.
std::optional<int64_t>
ParseWholeNumber(std::string_view text)
{
	text = Ascii::Trim(text);
	int64_t number = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
	if (error == std::errc::invalid_argument || end != text.data() + text.size())
		return std::nullopt;
	if (error == std::errc::result_out_of_range)
		return text.front() == '-' ? std::numeric_limits<int64_t>::min() : std::numeric_limits<int64_t>::max();
	return number;
}


// A number with a decimal point, in every locale
std::optional<double>
ParseNumber(std::string_view text)
{
	text = Ascii::Trim(text);
	double number = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number, std::chars_format::fixed);
	if (error != std::errc() || end != text.data() + text.size())
		return std::nullopt;
	return number;
}


// The shortest text for a number: "13", "15.5"
std::string
NumberToText(double number)
{
	char text[64];
	const auto [end, error] = std::to_chars(text, text + sizeof(text), number);
	return error == std::errc() ? std::string(text, end) : std::string();
}

} // namespace


PreferencesForm
PreferencesForm::From(const AppSettings& settings)
{
	return { std::to_string(settings.rowLimit), NumberToText(settings.editorFontSize),
		std::to_string(settings.refreshSeconds), settings.startTabsInManualCommit };
}


std::optional<PreferencesForm::Problem>
PreferencesForm::ApplyTo(AppSettings& settings) const
{
	// The row limit
	const std::optional<int64_t> rows = ParseWholeNumber(rowLimit);
	constexpr int kMaxRowLimit = std::numeric_limits<int>::max();
	if (!rows)
		return Problem{ Field::RowLimit, "The row limit must be a whole number (use 0 for no limit)." };
	if (*rows < 0)
		return Problem{ Field::RowLimit, "The row limit cannot be negative (use 0 for no limit)." };
	if (*rows > kMaxRowLimit) {
		return Problem{ Field::RowLimit, "The row limit can be at most " + NumberText::WithThousands(kMaxRowLimit)
			+ " (use 0 for no limit)." };
	}

	// The font size. The comparison is written so that "nan" does not pass it.
	const std::optional<double> fontSize = ParseNumber(editorFontSize);
	if (!fontSize || !(*fontSize >= kMinFontSize && *fontSize <= kMaxFontSize))
		return Problem{ Field::EditorFontSize, "The editor font size must be between 8 and 40." };

	// The refresh rate, with the same limits as the pages that use it
	const std::optional<int64_t> seconds = ParseWholeNumber(refreshSeconds);
	if (!seconds || *seconds < RefreshInterval::kMinSeconds || *seconds > RefreshInterval::kMaxSeconds) {
		return Problem{ Field::RefreshSeconds,
			"The refresh interval must be a whole number between 1 and 3600 seconds." };
	}

	// Everything is fine
	settings.rowLimit = static_cast<int>(*rows);
	settings.editorFontSize = *fontSize;
	settings.refreshSeconds = static_cast<int>(*seconds);
	settings.startTabsInManualCommit = startTabsInManualCommit;
	return std::nullopt;
}


std::vector<int>
RowLimit::Choices(int current)
{
	std::vector<int> choices = { 100, 1000, 10000, 100000, 1000000 };
	if (current > 0) {
		const auto place = std::lower_bound(choices.begin(), choices.end(), current);
		if (place == choices.end() || *place != current)
			choices.insert(place, current);
	}
	choices.push_back(0);
	return choices;
}

} // namespace spyhop
