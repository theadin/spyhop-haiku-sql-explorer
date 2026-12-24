#include "core/about/SplashMotion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>

namespace spyhop::SplashMotion {

namespace {

constexpr double kLeapSeconds = kCycleSeconds * kLeapFraction;

// The path of the orca's middle: a parabola from below the water on the left to below the water on the right
constexpr double kLeapStartX = 0.18;
constexpr double kLeapEndX = 0.82;
constexpr double kLeapTopY = 0.30;
constexpr double kLeapBottomY = 1.02;

// How strongly drops are pulled back down, per second squared
constexpr double kGravity = 3.2;

// Drips: one leaves the tail each time this many seconds have passed
constexpr double kDripInterval = 0.07;
constexpr double kDripRadius = 0.012;
constexpr double kDripLifeSeconds = 0.7;

// Ripples: two rings for each splash, the second a little later
constexpr double kRippleLifeSeconds = 1.1;
constexpr double kRippleDelaySeconds = 0.22;

constexpr double kSplashLifeSeconds = 0.45;

// The drops that a splash throws up. They are fixed and not random, so every leap looks the same.
struct BurstDrop {
	double speedX;
	double speedY;
	double radius;
};
constexpr BurstDrop kBurstDrops[] = {
	{ -0.46, -0.78, 0.012 }, { -0.34, -0.98, 0.015 }, { -0.22, -1.12, 0.013 }, { -0.12, -1.30, 0.016 },
	{ -0.04, -1.40, 0.014 }, { 0.04, -1.18, 0.017 }, { 0.12, -1.34, 0.013 }, { 0.20, -1.08, 0.015 },
	{ 0.30, -1.22, 0.012 }, { 0.38, -0.92, 0.014 }, { 0.48, -0.80, 0.011 }, { -0.28, -0.70, 0.011 },
	{ 0.24, -0.72, 0.011 }, { -0.08, -0.90, 0.013 },
};

// A place where the orca breaks the surface: when in the cycle, where, how big, and the sideways speed its spray gets
struct Crossing {
	double time;
	double x;
	double strength;
	double lean;
};


// The value folded into 0 to period, also when it is negative
double
Wrap(double value, double period)
{
	return std::fmod(std::fmod(value, period) + period, period);
}


// The speed along the path at a part u (0 to 1) of the leap, per second
Point
VelocityAt(double u)
{
	return { (kLeapEndX - kLeapStartX) / kLeapSeconds, (kLeapBottomY - kLeapTopY) * 4 * (2 * u - 1) / kLeapSeconds };
}


// The body is straight at both ends of the leap and arches most at the top
double
BendAt(double u)
{
	const double lift = std::sin(std::numbers::pi * std::clamp(u, 0.0, 1.0));
	return kMaxBend * lift * lift;
}


// x moves at a steady speed and y follows a parabola, like something that was thrown. The nose points where it goes.
Pose
PoseOnPath(double u)
{
	const double fromTop = 2 * u - 1;
	const Point speed = VelocityAt(u);
	return { kLeapStartX + (kLeapEndX - kLeapStartX) * u, kLeapTopY + (kLeapBottomY - kLeapTopY) * fromTop * fromTop,
		std::atan2(speed.y, speed.x), true, BendAt(u) };
}


// The tip of the nose (forward is 1) or of the tail (forward is -1) at a time of the leap
Point
EndPoint(double leapTime, double forward)
{
	const Pose pose = PoseOnPath(leapTime / kLeapSeconds);
	const BentPoint local = Bend(forward * 0.47, 0, pose.bend);
	const double cosine = std::cos(pose.angle);
	const double sine = std::sin(pose.angle);
	return { pose.x + (local.x * cosine - local.y * sine) * kLength, pose.y + (local.x * sine + local.y * cosine) * kLength };
}


// Finds the two splashes on the path, so they stay in step when the path is changed. Each starts when the nose goes through
// the surface, and is where the middle of the body goes through it.
std::array<Crossing, 2>
FindCrossings()
{
	constexpr int kSteps = 2000;
	std::optional<double> exitTime, entryTime, exitX, entryX;
	for (int step = 0; step <= kSteps; step++) {
		const double leapTime = kLeapSeconds * step / kSteps;
		const bool isNoseUnder = EndPoint(leapTime, 1).y > kWaterLine;
		const Pose middle = PoseOnPath(static_cast<double>(step) / kSteps);
		const bool isMiddleUnder = middle.y > kWaterLine;

		if (!exitTime && !isNoseUnder)
			exitTime = leapTime;
		else if (exitTime && !entryTime && isNoseUnder)
			entryTime = leapTime;
		if (!exitX && !isMiddleUnder)
			exitX = middle.x;
		else if (exitX && !entryX && isMiddleUnder)
			entryX = middle.x;
	}

	// Diving in makes the bigger splash. The spray leans forwards when the orca comes out, and backwards when it dives in.
	return { Crossing{ exitTime.value_or(0), exitX.value_or(kLeapStartX), 0.8, 0.12 },
		Crossing{ entryTime.value_or(kLeapSeconds), entryX.value_or(kLeapEndX), 1.0, -0.08 } };
}


const std::array<Crossing, 2>&
Crossings()
{
	static const std::array<Crossing, 2> crossings = FindCrossings();
	return crossings;
}

} // namespace


Pose
PoseAt(double seconds)
{
	const double u = Wrap(seconds, kCycleSeconds) / kLeapSeconds;
	Pose pose = PoseOnPath(std::min(u, 1.0));
	pose.isLeaping = u <= 1;
	return pose;
}


BentPoint
Bend(double x, double y, double bend)
{
	if (std::abs(bend) < 1e-9)
		return { x, y, 0 };

	// The point of the spine, on a circle whose centre is on the side of the belly
	const double angle = bend * x;
	const double spineX = std::sin(angle) / bend;
	const double spineY = (1 - std::cos(angle)) / bend;

	// Then out from the spine by y
	return { spineX - y * std::sin(angle), spineY + y * std::cos(angle), angle };
}


double
WaveY(double x, double seconds)
{
	return kWaterLine + 0.018 * std::sin(x * 10 + seconds * 2.6) + 0.008 * std::sin(x * 23 - seconds * 4.1);
}


std::vector<Drop>
DropsAt(double seconds)
{
	const double time = Wrap(seconds, kCycleSeconds);
	std::vector<Drop> drops;

	// The spray of each splash. Every drop flies on its own arc until it is back in the water.
	for (const Crossing& crossing : Crossings()) {
		const double age = Wrap(time - crossing.time, kCycleSeconds);
		for (const BurstDrop& drop : kBurstDrops) {
			const double speedX = drop.speedX * crossing.strength + crossing.lean;
			const double speedY = drop.speedY * crossing.strength;
			const double flightSeconds = -2 * speedY / kGravity;
			if (age >= flightSeconds)
				continue;

			// It appears as it leaves the water and fades at the end of its fall
			const double opacity = std::clamp(std::min(age / 0.05, (flightSeconds - age) / 0.2), 0.0, 1.0);
			drops.push_back({ crossing.x + speedX * age, kWaterLine + speedY * age + 0.5 * kGravity * age * age,
				drop.radius * (0.7 + 0.3 * crossing.strength), opacity });
		}
	}

	// The drips. Each leaves the tail with a little of the orca's speed and then falls.
	for (int drip = 0; drip * kDripInterval < kLeapSeconds; drip++) {
		const double leftAt = drip * kDripInterval;
		const Point tail = EndPoint(leftAt, -1);
		const double age = Wrap(time - leftAt, kCycleSeconds);
		const bool isTailInWater = tail.y > kWaterLine - 0.01;
		if (isTailInWater || age >= kDripLifeSeconds)
			continue;
		const Point speed = VelocityAt(leftAt / kLeapSeconds);
		const double y = tail.y + speed.y * 0.2 * age + 0.5 * kGravity * age * age;
		if (y < kWaterLine)
			drops.push_back({ tail.x + speed.x * 0.2 * age, y, kDripRadius, 0.85 * (1 - age / kDripLifeSeconds) });
	}
	return drops;
}


std::vector<Ripple>
RipplesAt(double seconds)
{
	std::vector<Ripple> ripples;
	for (const Crossing& crossing : Crossings()) {
		for (int ring = 0; ring < 2; ring++) {
			const double age = Wrap(seconds - crossing.time - ring * kRippleDelaySeconds, kCycleSeconds);
			if (age >= kRippleLifeSeconds)
				continue;
			const double progress = age / kRippleLifeSeconds;
			ripples.push_back({ crossing.x, 0.03 + 0.20 * progress, 0.75 * (1 - progress) * crossing.strength });
		}
	}
	return ripples;
}


std::vector<Splash>
SplashesAt(double seconds)
{
	std::vector<Splash> splashes;
	for (const Crossing& crossing : Crossings()) {
		const double age = Wrap(seconds - crossing.time, kCycleSeconds);
		if (age < kSplashLifeSeconds)
			splashes.push_back({ crossing.x, age / kSplashLifeSeconds, crossing.strength });
	}
	return splashes;
}

} // namespace spyhop::SplashMotion
