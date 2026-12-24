// Tests of the About window. They need no server.
#include <doctest/doctest.h>

#include <Bitmap.h>
#include <Button.h>
#include <StringView.h>

#include <cstdlib>
#include <string>

#include "app/about/AboutWindow.h"
#include "app/about/SplashView.h"
#include "core/AppInfo.h"
#include "core/about/SplashMotion.h"
#include "tests/app/TestApp.h"
#include "tests/app/WindowPicture.h"

using namespace spyhop;


TEST_CASE("About: the window shows the version and the orca moves until it is closed")
{
	AboutWindow* window = new AboutWindow();
	const BMessenger messenger(window);
	window->Show();
	REQUIRE(window->Lock());
	CHECK(std::string(dynamic_cast<BStringView*>(window->FindView("version"))->Text())
		== std::string("Version ") + AppInfo::kVersion);
	SplashView* splash = dynamic_cast<SplashView*>(window->FindView("splash"));
	window->Unlock();
	REQUIRE(splash != nullptr);

	// Several frames within a second. Fewer than the 30 it aims for, because other tests can keep the PC busy.
	CHECK(WaitUntil(window, [&] { return splash->FrameCount() >= 10; }, 1));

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
