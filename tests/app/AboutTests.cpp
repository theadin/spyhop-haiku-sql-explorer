// Tests of the About window and of the orca while something loads. They need no server.
#include <doctest/doctest.h>

#include <Bitmap.h>
#include <Button.h>
#include <GroupLayout.h>
#include <StringView.h>

#include <cstdlib>
#include <string>

#include "app/about/AboutWindow.h"
#include "app/about/SplashView.h"
#include "app/home/HomeView.h"
#include "app/support/LoadingPanel.h"
#include "core/AppInfo.h"
#include "core/about/SplashMotion.h"
#include "tests/app/TestApp.h"
#include "tests/app/WindowPicture.h"

using namespace spyhop;

// Haiku does not draw a window that others cover, so the orca stands still there. The tests that watch it (the suite "screen",
// which tools/app-tests.sh runs alone) therefore keep their window above all others.
static void
KeepOnTop(BWindow* window)
{
	window->SetFeel(B_FLOATING_ALL_WINDOW_FEEL);
}


TEST_CASE("About: the window shows the version and the orca moves until it is closed" * doctest::test_suite("screen"))
{
	AboutWindow* window = new AboutWindow();
	KeepOnTop(window);
	const BMessenger messenger(window);
	window->Show();
	REQUIRE(window->Lock());
	CHECK(std::string(dynamic_cast<BStringView*>(window->FindView("version"))->Text())
		== std::string("Version ") + AppInfo::kVersion);
	CHECK(std::string(dynamic_cast<BStringView*>(window->FindView("author"))->Text()).starts_with("Created by "));
	SplashView* splash = dynamic_cast<SplashView*>(window->FindView("splash"));
	window->Unlock();
	REQUIRE(splash != nullptr);

	// It keeps moving. It aims for 30 frames a second, but other tests can keep the PC busy.
	const bigtime_t start = system_time();
	CHECK(WaitUntil(window, [&] { return splash->FrameCount() >= 10; }, 10));
	MESSAGE("10 frames took " << (system_time() - start) / 1000 << " ms");

	REQUIRE(window->Lock());
	if (const char* folder = std::getenv("SPYHOP_TEST_SHOTS"))
		CHECK(SaveDialogPicture(window, std::string(folder) + "/about.png"));
	window->Unlock();

	// The OK button closes the window, which also has to end the clock's thread
	messenger.SendMessage(B_QUIT_REQUESTED);
	for (int attempt = 0; messenger.IsValid() && attempt < 100; attempt++)
		snooze(20000);
	CHECK_FALSE(messenger.IsValid());
}


TEST_CASE("About: every moment of the leap can be drawn")
{
	// A sheet with moments of one cycle, in the size of the window and enlarged
	constexpr int kColumns = 6;
	constexpr int kRows = 3;
	constexpr float kSize = 192;
	constexpr float kSmall = 96;

	// A view of its own for each picture, because each is drawn at the top left
	struct Moment : BView {
		Moment(BRect frame, double seconds)
			:
			BView(frame, "moment", B_FOLLOW_NONE, B_WILL_DRAW | B_SUBPIXEL_PRECISE),
			seconds(seconds)
		{
			SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		}
		void Draw(BRect) override { SplashView::DrawMoment(this, Bounds().Width() + 1, seconds); }
		const double seconds;
	};

	BWindow* window = new BWindow(BRect(0, 0, kColumns * (kSize + 8), kRows * (kSize + 8) + kSmall + 8), "Moments",
		B_TITLED_WINDOW, 0);
	const auto add = [&](float left, float top, float size, double seconds) {
		window->AddChild(new Moment(BRect(left, top, left + size - 1, top + size - 1), seconds));
	};
	for (int i = 0; i < kColumns * kRows; i++) {
		add(4 + (i % kColumns) * (kSize + 8), 4 + (i / kColumns) * (kSize + 8), kSize,
			SplashMotion::kCycleSeconds * i / (kColumns * kRows));
	}
	for (int i = 0; i < 11; i++)
		add(4 + i * (kSmall + 8), 4 + kRows * (kSize + 8), kSmall, SplashMotion::kCycleSeconds * i / 11);

	const char* folder = std::getenv("SPYHOP_TEST_SHOTS");
	CHECK(SaveDialogPicture(window, std::string(folder != nullptr ? folder : "/tmp") + "/moments.png"));

	// It was never shown, so its thread does not run
	window->Lock();
	window->Quit();
}


TEST_CASE("Loading: the orca appears only when it takes a while, and the content comes back" * doctest::test_suite("screen"))
{
	BWindow* window = new BWindow(BRect(100, 100, 500, 400), "Loading", B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS);
	KeepOnTop(window);
	BStringView* content = new BStringView("content", "The content");
	LoadingPanel* panel = new LoadingPanel(content);
	window->SetLayout(new BGroupLayout(B_VERTICAL));
	window->AddChild(panel);
	window->Show();

	// A quick answer
	REQUIRE(window->Lock());
	SplashView* splash = dynamic_cast<SplashView*>(panel->FindView("splash"));
	panel->Begin("Quick…");
	window->Unlock();
	snooze(50000);
	REQUIRE(window->Lock());
	panel->End();
	window->Unlock();
	CHECK_FALSE(WaitUntil(window, [&] { return panel->IsCovered(); }, 0.5));

	// A slow one
	REQUIRE(window->Lock());
	CHECK(splash->FrameCount() == 0);
	panel->Begin("Loading accounts…");
	CHECK_FALSE(panel->IsCovered());
	window->Unlock();
	CHECK(WaitUntil(window, [&] { return panel->IsCovered() && content->IsHidden(); }, 1));
	CHECK(WaitUntil(window, [&] { return splash->FrameCount() >= 10; }, 10));

	// The text can change meanwhile
	REQUIRE(window->Lock());
	panel->Begin("Applying the changes…");
	CHECK(panel->IsCovered());
	CHECK(panel->Text() == "Applying the changes…");
	if (const char* folder = std::getenv("SPYHOP_TEST_SHOTS"))
		CHECK(SaveViewPicture(panel, std::string(folder) + "/loading.png"));
	panel->End();
	CHECK_FALSE(content->IsHidden());
	CHECK_FALSE(panel->IsCovered());
	window->Unlock();

	// It stands still afterwards, except for a frame that was on its way
	snooze(100000);
	REQUIRE(window->Lock());
	const int frameCount = splash->FrameCount();
	window->Unlock();
	snooze(200000);
	REQUIRE(window->Lock());
	CHECK(splash->FrameCount() == frameCount);
	window->Quit();
}


TEST_CASE("Loading: the connection list shows the orca while it connects" * doctest::test_suite("screen"))
{
	BWindow* window = new BWindow(BRect(100, 100, 900, 500), "Home", B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS);
	KeepOnTop(window);
	HomeView* home = new HomeView();
	window->SetLayout(new BGroupLayout(B_VERTICAL));
	window->AddChild(home);
	window->Show();
	REQUIRE(window->Lock());
	SplashView* splash = dynamic_cast<SplashView*>(home->FindView("splash"));
	window->Unlock();

	// The list has its size only after the window was laid out
	CHECK(WaitUntil(window, [&] { return home->FindView("connections")->Bounds().Height() > 0; }, 10));
	REQUIRE(window->Lock());
	BView* list = home->FindView("connections");
	const float listHeight = list->Bounds().Height();
	CHECK(splash->IsHidden());

	home->ShowProgress("Connecting to Local…");
	window->Unlock();
	CHECK(WaitUntil(window, [&] { return !splash->IsHidden() && splash->FrameCount() >= 5; }, 10));
	REQUIRE(window->Lock());
	CHECK(list->Bounds().Height() == listHeight);
	if (const char* folder = std::getenv("SPYHOP_TEST_SHOTS"))
		CHECK(SaveViewPicture(home, std::string(folder) + "/connecting.png"));

	// Any other text ends it
	home->SetStatus("Cannot connect to Local", true);
	CHECK(splash->IsHidden());
	window->Quit();
}
