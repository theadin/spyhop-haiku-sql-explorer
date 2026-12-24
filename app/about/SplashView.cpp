#include "app/about/SplashView.h"

#include <ControlLook.h>
#include <GradientLinear.h>
#include <Messenger.h>
#include <Shape.h>
#include <Window.h>

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

#include "core/about/SplashMotion.h"

namespace spyhop {

namespace {

using SplashMotion::BentPoint;
using SplashMotion::Point;
using SplashMotion::Pose;

constexpr uint32 kMessageNextFrame = 'spnf';

// About 30 frames a second
constexpr std::chrono::milliseconds kFrameTime(33);

constexpr rgb_color kSkyTop = { 0x1D, 0x5F, 0xB4, 255 };
constexpr rgb_color kSkyBottom = { 0x6F, 0xB6, 0xEE, 255 };
constexpr rgb_color kWaterTop = { 0x17, 0x67, 0xC4, 255 };
constexpr rgb_color kWaterBottom = { 0x08, 0x31, 0x74, 255 };
constexpr rgb_color kBodyTop = { 0x34, 0x40, 0x5E, 255 };
constexpr rgb_color kBodyBottom = { 0x0C, 0x12, 0x22, 255 };
constexpr rgb_color kPatch = { 0xF7, 0xFA, 0xFF, 255 };
constexpr rgb_color kSaddle = { 0x7D, 0x8A, 0xA6, 255 };
constexpr rgb_color kSun = { 0xFF, 0xF4, 0xD2, 255 };
constexpr rgb_color kFoam = { 0xFF, 0xFF, 0xFF, 255 };
constexpr rgb_color kCrest = { 0xCF, 0xEA, 0xFF, 255 };
constexpr rgb_color kBorder = { 0x9C, 0xCB, 0xF5, 255 };

// The orca's shapes in its own units: 1 long, the nose at x = 0.5, the back at negative y. Each is a start point and then
// curves of three points: two control points and the end.

// Nose to tail along the back, and back along the belly
constexpr Point kBody[] = {
	{ 0.50, 0.020 }, // the tip of the nose
	{ 0.505, -0.060 }, { 0.45, -0.115 }, { 0.35, -0.135 }, // the round head
	{ 0.26, -0.150 }, { 0.17, -0.155 }, { 0.11, -0.150 }, // the back, to the fin
	{ 0.08, -0.230 }, { 0.04, -0.320 }, { -0.04, -0.400 }, // the front edge of the fin
	{ -0.03, -0.300 }, { -0.03, -0.200 }, { -0.07, -0.130 }, // the back edge of the fin
	{ -0.17, -0.105 }, { -0.30, -0.055 }, { -0.38, -0.026 }, // the back, to the tail
	{ -0.44, -0.040 }, { -0.50, -0.100 }, { -0.585, -0.135 }, // the upper fluke
	{ -0.555, -0.065 }, { -0.525, -0.020 }, { -0.500, 0.000 }, // to the notch
	{ -0.525, 0.020 }, { -0.555, 0.065 }, { -0.585, 0.135 }, // the lower fluke
	{ -0.50, 0.100 }, { -0.44, 0.040 }, { -0.38, 0.026 },
	{ -0.28, 0.060 }, { -0.12, 0.125 }, { 0.04, 0.140 }, // the belly
	{ 0.16, 0.148 }, { 0.36, 0.110 }, { 0.45, 0.075 }, // under the chin
	{ 0.48, 0.062 }, { 0.50, 0.045 }, { 0.50, 0.020 }, // up to the nose
};

// The black flipper, which lies over the white belly
constexpr Point kFlipper[] = {
	{ 0.24, 0.100 },
	{ 0.20, 0.160 }, { 0.15, 0.230 }, { 0.10, 0.275 },
	{ 0.07, 0.300 }, { 0.03, 0.285 }, { 0.05, 0.255 },
	{ 0.08, 0.215 }, { 0.10, 0.170 }, { 0.11, 0.110 },
};

// The white of the chin, the belly and the flank. It reaches outside the body, and only the part inside is shown.
constexpr Point kBelly[] = {
	{ 0.56, 0.035 },
	{ 0.40, 0.062 }, { 0.25, 0.078 }, { 0.10, 0.088 },
	{ 0.00, 0.094 }, { -0.08, 0.075 }, { -0.14, 0.030 },
	{ -0.18, -0.005 }, { -0.24, -0.030 }, { -0.31, -0.020 },
	{ -0.26, 0.020 }, { -0.21, 0.090 }, { -0.20, 0.320 },
	{ 0.07, 0.320 }, { 0.33, 0.320 }, { 0.60, 0.320 },
};

// The light on the wet back
constexpr Point kGlint[] = {
	{ 0.43, -0.085 },
	{ 0.35, -0.118 }, { 0.24, -0.130 }, { 0.14, -0.128 },
};


rgb_color
WithOpacity(rgb_color colour, double opacity)
{
	colour.alpha = static_cast<uint8>(std::lround(std::clamp(opacity, 0.0, 1.0) * 255));
	return colour;
}


Point
Middle(Point first, Point second)
{
	return { (first.x + second.x) / 2, (first.y + second.y) / 2 };
}


// An oval, turned by an angle. FillEllipse cannot turn one.
BShape
Oval(BPoint centre, float radiusX, float radiusY, double angle)
{
	const double cosine = std::cos(angle);
	const double sine = std::sin(angle);
	const auto at = [&](double x, double y) {
		x *= radiusX;
		y *= radiusY;
		return BPoint(centre.x + x * cosine - y * sine, centre.y + x * sine + y * cosine);
	};

	// Four curves; this is how far their control points are from the corners of a quarter
	constexpr double k = 0.5523;
	BShape oval;
	oval.MoveTo(at(1, 0));
	oval.BezierTo(at(1, k), at(k, 1), at(0, 1));
	oval.BezierTo(at(-k, 1), at(-1, k), at(-1, 0));
	oval.BezierTo(at(-1, -k), at(-k, -1), at(0, -1));
	oval.BezierTo(at(k, -1), at(1, -k), at(1, 0));
	oval.Close();
	return oval;
}


BShape
RoundedSquare(BRect frame, float radius)
{
	const float k = radius * (1 - 0.5523f);
	BShape shape;
	shape.MoveTo(BPoint(frame.left + radius, frame.top));
	shape.LineTo(BPoint(frame.right - radius, frame.top));
	shape.BezierTo(BPoint(frame.right - k, frame.top), BPoint(frame.right, frame.top + k),
		BPoint(frame.right, frame.top + radius));
	shape.LineTo(BPoint(frame.right, frame.bottom - radius));
	shape.BezierTo(BPoint(frame.right, frame.bottom - k), BPoint(frame.right - k, frame.bottom),
		BPoint(frame.right - radius, frame.bottom));
	shape.LineTo(BPoint(frame.left + radius, frame.bottom));
	shape.BezierTo(BPoint(frame.left + k, frame.bottom), BPoint(frame.left, frame.bottom - k),
		BPoint(frame.left, frame.bottom - radius));
	shape.LineTo(BPoint(frame.left, frame.top + radius));
	shape.BezierTo(BPoint(frame.left, frame.top + k), BPoint(frame.left + k, frame.top),
		BPoint(frame.left + radius, frame.top));
	shape.Close();
	return shape;
}


// Draws one moment. Every method draws one part of the picture.
class Painter {
public:
	Painter(BView* view, float size, double seconds)
		:
		fView(view),
		fSize(size),
		fSeconds(seconds)
	{
	}

	void DrawAll();

private:
	void DrawSun();
	void DrawOrca();
	void DrawWater();
	void DrawRipples();
	void DrawSplashes();
	void DrawDrops();

	void Fill(BShape& shape, rgb_color colour);
	void Fill(BShape& shape, const BGradient& gradient);
	void Stroke(BShape& shape, rgb_color colour, float width);

	// A place in the picture
	BPoint At(double x, double y) const { return BPoint(x * fSize, y * fSize); }

	// From the orca's own units to the picture, with its place, heading and arch at this moment
	BPoint OnOrca(const Pose& pose, double x, double y) const;
	BShape OrcaShape(const Pose& pose, std::span<const Point> outline, bool isClosed) const;
	void FillOrcaShape(const Pose& pose, std::span<const Point> outline, BShape& shape);
	void DrawPatch(const Pose& pose, rgb_color colour, double x, double y, double tilt, double radiusX, double radiusY);

	BView* const fView;
	const float fSize;
	const double fSeconds;
};


void
Painter::Fill(BShape& shape, rgb_color colour)
{
	// Shapes are drawn from the place of the pen
	fView->SetHighColor(colour);
	fView->MovePenTo(B_ORIGIN);
	fView->FillShape(&shape);
}


void
Painter::Fill(BShape& shape, const BGradient& gradient)
{
	fView->MovePenTo(B_ORIGIN);
	fView->FillShape(&shape, gradient);
}


void
Painter::Stroke(BShape& shape, rgb_color colour, float width)
{
	fView->SetHighColor(colour);
	fView->SetPenSize(width);
	fView->MovePenTo(B_ORIGIN);
	fView->StrokeShape(&shape);
}


void
Painter::DrawAll()
{
	fView->PushState();
	fView->SetDrawingMode(B_OP_ALPHA);
	fView->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	fView->SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);

	const float radius = fSize * 0.14f;
	const BRect frame(0, 0, fSize, fSize);
	BShape tile = RoundedSquare(frame, radius);
	BGradientLinear sky(At(0, 0), At(0, 1));
	sky.AddColor(kSkyTop, 0);
	sky.AddColor(kSkyBottom, 0.75f * 255);
	sky.AddColor(kSkyBottom, 255);
	Fill(tile, sky);

	// Everything else stays inside the round corners. The water is in front of the part of the orca that is in it.
	fView->PushState();
	fView->MovePenTo(B_ORIGIN);
	fView->ClipToShape(&tile);
	DrawSun();
	DrawOrca();
	DrawWater();
	DrawRipples();
	DrawSplashes();
	DrawDrops();
	fView->PopState();

	// The border is drawn last, so nothing covers it
	const float width = std::max(1.0f, fSize * 0.025f);
	BShape border = RoundedSquare(frame.InsetByCopy(width / 2, width / 2), radius - width / 2);
	Stroke(border, kBorder, width);
	fView->PopState();
}


void
Painter::DrawSun()
{
	// The glow is several faint circles on top of each other, so it fades towards the outside
	const BPoint centre = At(0.82, 0.17);
	fView->SetHighColor(WithOpacity(kSun, 0.07));
	for (int ring = 0; ring < 6; ring++) {
		const float radius = (0.16f - ring * 0.016f) * fSize;
		fView->FillEllipse(centre, radius, radius);
	}
	fView->SetHighColor(kSun);
	fView->FillEllipse(centre, 0.055f * fSize, 0.055f * fSize);
}


// #pragma mark - The orca


BPoint
Painter::OnOrca(const Pose& pose, double x, double y) const
{
	const double cosine = std::cos(pose.angle);
	const double sine = std::sin(pose.angle);
	return At(pose.x + (x * cosine - y * sine) * SplashMotion::kLength, pose.y + (x * sine + y * cosine) * SplashMotion::kLength);
}


BShape
Painter::OrcaShape(const Pose& pose, std::span<const Point> outline, bool isClosed) const
{
	const auto bent = [&](Point point) {
		const BentPoint result = SplashMotion::Bend(point.x, point.y, pose.bend);
		return OnOrca(pose, result.x, result.y);
	};

	// Each curve is split in its middle before it is bent. Bending only the points of a long curve would cut the corner.
	BShape shape;
	shape.MoveTo(bent(outline[0]));
	for (size_t i = 0; i + 3 < outline.size(); i += 3) {
		const Point a = Middle(outline[i], outline[i + 1]);
		const Point b = Middle(outline[i + 1], outline[i + 2]);
		const Point c = Middle(outline[i + 2], outline[i + 3]);
		const Point ab = Middle(a, b);
		const Point bc = Middle(b, c);
		shape.BezierTo(bent(a), bent(ab), bent(Middle(ab, bc)));
		shape.BezierTo(bent(bc), bent(c), bent(outline[i + 3]));
	}
	if (isClosed)
		shape.Close();
	return shape;
}


void
Painter::FillOrcaShape(const Pose& pose, std::span<const Point> outline, BShape& shape)
{
	// The dark skin is lighter along the back, so the body looks round. The colours go from the highest to the lowest point
	// of the shape as the orca sees it, and turn with it.
	double top = 1;
	double bottom = -1;
	for (size_t i = 0; i < outline.size(); i += 3) {
		const double y = SplashMotion::Bend(outline[i].x, outline[i].y, pose.bend).y;
		top = std::min(top, y);
		bottom = std::max(bottom, y);
	}
	BGradientLinear skin(OnOrca(pose, 0, top), OnOrca(pose, 0, bottom));
	skin.AddColor(kBodyTop, 0);
	skin.AddColor(kBodyBottom, 0.6f * 255);
	skin.AddColor(kBodyBottom, 255);
	Fill(shape, skin);
}


void
Painter::DrawPatch(const Pose& pose, rgb_color colour, double x, double y, double tilt, double radiusX, double radiusY)
{
	// The patch moves and turns with the bent spine
	const BentPoint place = SplashMotion::Bend(x, y, pose.bend);
	const float scale = SplashMotion::kLength * fSize;
	BShape patch = Oval(OnOrca(pose, place.x, place.y), radiusX * scale, radiusY * scale, pose.angle + place.angle + tilt);
	Fill(patch, colour);
}


void
Painter::DrawOrca()
{
	const Pose pose = SplashMotion::PoseAt(fSeconds);
	if (!pose.isLeaping)
		return;
	BShape body = OrcaShape(pose, kBody, true);
	FillOrcaShape(pose, kBody, body);

	// The markings, which end where the body ends: the belly, the patch behind the eye, and the saddle behind the fin
	fView->PushState();
	fView->MovePenTo(B_ORIGIN);
	fView->ClipToShape(&body);
	BShape belly = OrcaShape(pose, kBelly, true);
	Fill(belly, kPatch);
	DrawPatch(pose, kPatch, 0.27, -0.060, -0.18, 0.072, 0.028);
	DrawPatch(pose, WithOpacity(kSaddle, 0.7), -0.14, -0.108, 0.12, 0.075, 0.022);
	fView->PopState();

	BShape flipper = OrcaShape(pose, kFlipper, true);
	FillOrcaShape(pose, kFlipper, flipper);
	BShape glint = OrcaShape(pose, kGlint, false);
	Stroke(glint, WithOpacity(kFoam, 0.45), std::max(0.9, 0.018 * SplashMotion::kLength * fSize));
}


// #pragma mark - The water


void
Painter::DrawWater()
{
	constexpr int kSteps = 32;
	BShape water;
	BShape crest;
	water.MoveTo(At(0, 1));
	for (int step = 0; step <= kSteps; step++) {
		const double x = static_cast<double>(step) / kSteps;
		const BPoint point = At(x, SplashMotion::WaveY(x, fSeconds));
		water.LineTo(point);
		step == 0 ? crest.MoveTo(point) : crest.LineTo(point);
	}
	water.LineTo(At(1, 1));
	water.Close();

	// A little see-through, so the part of the orca that is under water still shows
	BGradientLinear depth(At(0, SplashMotion::kWaterLine), At(0, 1));
	depth.AddColor(WithOpacity(kWaterTop, 0.88), 0);
	depth.AddColor(WithOpacity(kWaterBottom, 0.88), 255);
	Fill(water, depth);
	Stroke(crest, kCrest, std::max(1.0f, fSize * 0.022f));
}


void
Painter::DrawRipples()
{
	fView->SetPenSize(std::max(0.8f, fSize * 0.018f));
	for (const SplashMotion::Ripple& ripple : SplashMotion::RipplesAt(fSeconds)) {
		fView->SetHighColor(WithOpacity(kFoam, ripple.opacity));
		fView->StrokeEllipse(At(ripple.x, SplashMotion::kWaterLine + 0.02), ripple.radius * fSize, ripple.radius * fSize * 0.25f);
	}
}


void
Painter::DrawSplashes()
{
	for (const SplashMotion::Splash& splash : SplashMotion::SplashesAt(fSeconds)) {
		// The foam spreads and fades
		const BPoint base = At(splash.x, SplashMotion::kWaterLine + 0.01);
		const float foamWidth = (0.06 + 0.07 * splash.progress) * splash.strength * fSize;
		fView->SetHighColor(WithOpacity(kFoam, 0.85 * (1 - splash.progress)));
		fView->FillEllipse(base, foamWidth, foamWidth * 0.28f);

		// Five blades of water that rise and fall back, the tallest in the middle
		const float height = std::sin(M_PI * splash.progress) * 0.16 * splash.strength * fSize;
		if (height < 0.5f)
			continue;
		const float halfBase = std::max(0.6f, 0.022f * fSize);
		for (int blade = -2; blade <= 2; blade++) {
			const float lean = blade * 0.42f;
			const float length = height * (1 - 0.18f * std::abs(blade));
			const BPoint root(base.x + blade * halfBase * 1.6f, base.y);
			const BPoint tip(root.x + std::sin(lean) * length, root.y - std::cos(lean) * length);

			// Each edge is a curve with one control point, which a BShape needs as two
			const auto edge = [&](BShape& shape, BPoint from, BPoint control, BPoint to) {
				shape.BezierTo(BPoint(from.x + (control.x - from.x) * 2 / 3, from.y + (control.y - from.y) * 2 / 3),
					BPoint(to.x + (control.x - to.x) * 2 / 3, to.y + (control.y - to.y) * 2 / 3), to);
			};
			const BPoint left(root.x - halfBase, root.y);
			const BPoint right(root.x + halfBase, root.y);
			const float middleY = (root.y + tip.y) / 2;
			BShape shape;
			shape.MoveTo(left);
			edge(shape, left, BPoint(root.x - halfBase * 0.3f, middleY), tip);
			edge(shape, tip, BPoint(root.x + halfBase * 0.3f, middleY), right);
			shape.Close();
			Fill(shape, WithOpacity(kFoam, 0.9 - 0.4 * splash.progress));
		}
	}
}


void
Painter::DrawDrops()
{
	// Never much smaller than a pixel, so they show in a small picture too
	for (const SplashMotion::Drop& drop : SplashMotion::DropsAt(fSeconds)) {
		const float radius = std::max(0.6, drop.radius * fSize);
		fView->SetHighColor(WithOpacity(kFoam, drop.opacity));
		fView->FillEllipse(At(drop.x, drop.y), radius, radius * 1.15f);
	}
}

} // namespace


// #pragma mark - SplashView


bigtime_t (*SplashView::clock)() = system_time;


SplashView::SplashView(int32 size)
	:
	BView("splash", B_WILL_DRAW),
	fStart(clock())
{
	// The frame covers the whole view, so nothing has to be drawn behind it
	SetViewColor(B_TRANSPARENT_COLOR);
	const BSize scaledSize = BControlLook::ComposeIconSize(size);
	SetExplicitSize(scaledSize);

	fFrame = std::make_unique<BBitmap>(BRect(B_ORIGIN, scaledSize), B_BITMAP_ACCEPTS_VIEWS, B_RGB32);
	if (fFrame->InitCheck() == B_OK) {
		fFrameView = new BView(fFrame->Bounds(), "frame", B_FOLLOW_NONE, B_WILL_DRAW | B_SUBPIXEL_PRECISE);
		fFrame->AddChild(fFrameView);
	}
}


SplashView::~SplashView()
{
	StopClock();
}


void
SplashView::AttachedToWindow()
{
	BView::AttachedToWindow();
	if (fIsRunning)
		StartClock();
}


void
SplashView::SetRunning(bool isRunning)
{
	if (isRunning == fIsRunning)
		return;
	fIsRunning = isRunning;
	if (!isRunning)
		StopClock();
	else if (Window() != nullptr)
		StartClock();
}


void
SplashView::StartClock()
{
	fIsStopping = false;
	fIsFramePending = false;
	fClock = std::thread([this, messenger = BMessenger(this)] {
		std::unique_lock lock(fClockLock);
		while (!fClockStop.wait_for(lock, kFrameTime, [this] { return fIsStopping; })) {
			if (fIsFramePending.exchange(true))
				continue;

			// Without waiting: the window can be waiting for this thread to end
			BMessage message(kMessageNextFrame);
			if (messenger.SendMessage(&message, static_cast<BHandler*>(nullptr), 0) != B_OK)
				fIsFramePending = false;
		}
	});
}


void
SplashView::DetachedFromWindow()
{
	StopClock();
	BView::DetachedFromWindow();
}


void
SplashView::StopClock()
{
	if (!fClock.joinable())
		return;
	{
		std::lock_guard lock(fClockLock);
		fIsStopping = true;
	}
	fClockStop.notify_all();
	fClock.join();
}


void
SplashView::MessageReceived(BMessage* message)
{
	if (message->what == kMessageNextFrame) {
		fIsFramePending = false;
		Invalidate();
		return;
	}
	BView::MessageReceived(message);
}


void
SplashView::Draw(BRect)
{
	if (fFrameView == nullptr || !fFrame->Lock())
		return;

	// The corners show the background of the window
	fFrameView->SetHighColor(ui_color(B_PANEL_BACKGROUND_COLOR));
	fFrameView->FillRect(fFrameView->Bounds());
	DrawMoment(fFrameView, fFrame->Bounds().Width() + 1, (clock() - fStart) / 1e6);
	fFrameView->Sync();
	fFrame->Unlock();
	DrawBitmap(fFrame.get(), B_ORIGIN);
	fFrameCount++;
}


void
SplashView::DrawMoment(BView* view, float size, double seconds)
{
	Painter(view, size, seconds).DrawAll();
}

} // namespace spyhop
