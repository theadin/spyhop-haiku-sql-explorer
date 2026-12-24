#pragma once

#include <Bitmap.h>
#include <View.h>

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace spyhop {

// A small picture of the sea in which the orca of the app's icon leaps out of the water and dives back in, over and over.
// SplashMotion works out the movement, and this class draws it. It moves while it is in a window, unless it is paused. The
// picture has its own fixed colours, like an icon.
class SplashView : public BView {
public:
	// The side of the picture, for the standard font size
	explicit SplashView(int32 size = 96);
	~SplashView() override;

	void AttachedToWindow() override;
	void DetachedFromWindow() override;
	void MessageReceived(BMessage* message) override;
	void Draw(BRect updateRect) override;

	// A picture that is not shown should not run, because it would use the processor for nothing
	void SetRunning(bool isRunning);

	// Where the time comes from. The recorder in tools/recorder has a clock of its own, which waits for each picture.
	static bigtime_t (*clock)();

	// Draws one moment of the animation into a square at the top left of a view
	static void DrawMoment(BView* view, float size, double seconds);

	// How many frames were drawn
	int FrameCount() const { return fFrameCount; }

private:
	void StartClock();
	void StopClock();

	// The frame is drawn here first, so the screen never shows half of one. The view belongs to the bitmap.
	std::unique_ptr<BBitmap> fFrame;
	BView* fFrameView = nullptr;
	const bigtime_t fStart;
	bool fIsRunning = true;
	int fFrameCount = 0;

	// The thread that asks for the next frame. Haiku's own timers are too slow for a smooth movement.
	std::thread fClock;
	std::mutex fClockLock;
	std::condition_variable fClockStop;
	bool fIsStopping = false;

	// Whether a frame was asked for and is not drawn yet, so a busy window does not collect them
	std::atomic<bool> fIsFramePending = false;
};

} // namespace spyhop
