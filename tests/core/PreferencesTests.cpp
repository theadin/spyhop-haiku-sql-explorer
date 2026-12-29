// Tests of the check behind the Preferences window. The limits are those of SettingsDialog in the C# app.
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "core/preferences/PreferencesForm.h"
#include "tests/core/TempFolder.h"

using namespace spyhop;
using Field = PreferencesForm::Field;

namespace {

// The field that is reported as wrong, or empty when the form is accepted. The settings must not change when it is not.
std::optional<Field>
WrongField(const PreferencesForm& form)
{
	AppSettings settings;
	settings.rowLimit = 321;
	settings.editorFontSize = 17;
	settings.refreshSeconds = 9;
	const std::optional<PreferencesForm::Problem> problem = form.ApplyTo(settings);
	if (!problem)
		return std::nullopt;
	CHECK_FALSE(problem->text.empty());
	CHECK(settings.rowLimit == 321);
	CHECK(settings.editorFontSize == 17);
	CHECK(settings.refreshSeconds == 9);
	CHECK_FALSE(settings.startTabsInManualCommit);
	return problem->field;
}

} // namespace


TEST_CASE("Preferences: the form shows the settings")
{
	PreferencesForm form = PreferencesForm::From(AppSettings());
	CHECK(form.rowLimit == "1000");
	CHECK(form.editorFontSize == "13");
	CHECK(form.refreshSeconds == "2");
	CHECK_FALSE(form.startTabsInManualCommit);

	AppSettings settings;
	settings.rowLimit = 0;
	settings.editorFontSize = 15.5;
	settings.startTabsInManualCommit = true;
	form = PreferencesForm::From(settings);
	CHECK(form.rowLimit == "0");
	CHECK(form.editorFontSize == "15.5");
	CHECK(form.startTabsInManualCommit);
}

TEST_CASE("Preferences: valid values are taken over, and the other settings stay")
{
	AppSettings settings;
	settings.acceptedDisclaimerVersion = 3;
	settings.reopenConnections = true;
	const PreferencesForm form = { " 250 ", "15.5", "3600", true };
	CHECK_FALSE(form.ApplyTo(settings).has_value());
	CHECK(settings.rowLimit == 250);
	CHECK(settings.editorFontSize == 15.5);
	CHECK(settings.refreshSeconds == 3600);
	CHECK(settings.startTabsInManualCommit);
	CHECK(settings.acceptedDisclaimerVersion == 3);
	CHECK(settings.reopenConnections);
}

TEST_CASE("Preferences: the limits of every field")
{
	// The limits themselves are allowed
	CHECK_FALSE(WrongField({ "0", "8", "1", true }).has_value());
	CHECK_FALSE(WrongField({ "2147483647", "40", "3600", true }).has_value());

	for (const std::string text : { "-1", "", " ", "abc", "10x", "1.5", "1,000", "2147483648", "99999999999999999999",
			"-99999999999999999999" }) {
		CAPTURE(text);
		CHECK(WrongField({ text, "13", "2", true }) == Field::RowLimit);
	}
	for (const std::string text : { "7.9", "40.1", "-13", "", "big", "13pt", "nan", "inf", "1e1" }) {
		CAPTURE(text);
		CHECK(WrongField({ "100", text, "2", true }) == Field::EditorFontSize);
	}
	for (const std::string text : { "0", "3601", "-2", "", "2.5", "99999999999999999999" }) {
		CAPTURE(text);
		CHECK(WrongField({ "100", "13", text, true }) == Field::RefreshSeconds);
	}

	// With several wrong fields the first one is named
	CHECK(WrongField({ "-1", "1", "0", true }) == Field::RowLimit);
	CHECK(WrongField({ "1", "1", "0", true }) == Field::EditorFontSize);
}

TEST_CASE("Preferences: the messages say what is wrong")
{
	AppSettings settings;
	const auto textFor = [&](const PreferencesForm& form) { return form.ApplyTo(settings)->text; };
	CHECK(textFor({ "-1", "13", "2", false }) == "The row limit cannot be negative (use 0 for no limit).");
	CHECK(textFor({ "x", "13", "2", false }) == "The row limit must be a whole number (use 0 for no limit).");
	CHECK(textFor({ "2147483648", "13", "2", false }) == "The row limit can be at most 2,147,483,647 (use 0 for no limit).");
	CHECK(textFor({ "1", "50", "2", false }) == "The editor font size must be between 8 and 40.");
	CHECK(textFor({ "1", "13", "0", false }) == "The refresh interval must be a whole number between 1 and 3600 seconds.");
}

TEST_CASE("Preferences: the commit mode is saved, and is off when the file does not have it")
{
	const TempFolder folder;
	const SettingsStore store(folder.Path());
	CHECK_FALSE(store.Load().startTabsInManualCommit);
	AppSettings settings;
	REQUIRE_FALSE(PreferencesForm{ "77", "20", "30", true }.ApplyTo(settings).has_value());
	REQUIRE(store.Save(settings));
	const AppSettings loaded = SettingsStore(folder.Path()).Load();
	CHECK(loaded.rowLimit == 77);
	CHECK(loaded.editorFontSize == 20);
	CHECK(loaded.refreshSeconds == 30);
	CHECK(loaded.startTabsInManualCommit);
}

TEST_CASE("Preferences: the row limit in use is always offered")
{
	CHECK(RowLimit::Choices(1000) == std::vector<int>{ 100, 1000, 10000, 100000, 1000000, 0 });
	CHECK(RowLimit::Choices(0) == std::vector<int>{ 100, 1000, 10000, 100000, 1000000, 0 });
	CHECK(RowLimit::Choices(250) == std::vector<int>{ 100, 250, 1000, 10000, 100000, 1000000, 0 });
	CHECK(RowLimit::Choices(5000000) == std::vector<int>{ 100, 1000, 10000, 100000, 1000000, 5000000, 0 });
}
