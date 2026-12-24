// Tests of the leaping orca's movement in the About window.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "core/about/SplashMotion.h"

using namespace spyhop;
using namespace spyhop::SplashMotion;

namespace {

constexpr double kLeapSeconds = kCycleSeconds * kLeapFraction;

} // namespace


TEST_CASE("Splash: the orca leaves the water nose up and dives back nose down")
{
	// The middle is still under water at the start
	const Pose start = PoseAt(0);
	CHECK(start.isLeaping);
	CHECK(start.y > kWaterLine);
	CHECK(start.angle < -std::numbers::pi / 3);

	const Pose top = PoseAt(kLeapSeconds / 2);
	CHECK(top.y < kWaterLine - 0.3);
	CHECK(std::abs(top.angle) < 0.01);

	const Pose end = PoseAt(kLeapSeconds * 0.999);
	CHECK(end.y > kWaterLine);
	CHECK(end.angle > std::numbers::pi / 3);
	CHECK(end.x > start.x);
}

TEST_CASE("Splash: the body is straight at both ends of the leap and arched at the top")
{
	const double rising = PoseAt(kLeapSeconds * 0.25).bend;
	CHECK(PoseAt(0).bend < 0.01);
	CHECK(rising > 0.1);
	CHECK(rising < kMaxBend - 0.1);
	CHECK(PoseAt(kLeapSeconds / 2).bend == doctest::Approx(kMaxBend));
	CHECK(PoseAt(kLeapSeconds * 0.75).bend == doctest::Approx(rising));
	CHECK(PoseAt(kLeapSeconds * 0.999).bend < 0.01);
}

TEST_CASE("Splash: bending keeps the middle and moves both ends towards the belly")
{
	const BentPoint straight = Bend(0.3, -0.1, 0);
	CHECK(straight.x == 0.3);
	CHECK(straight.y == -0.1);
	CHECK(straight.angle == 0);

	const BentPoint middle = Bend(0, -0.1, 1.4);
	CHECK(middle.x == doctest::Approx(0));
	CHECK(middle.y == doctest::Approx(-0.1));
	CHECK(middle.angle == doctest::Approx(0));

	const BentPoint nose = Bend(0.5, 0, 1.4);
	const BentPoint tail = Bend(-0.5, 0, 1.4);
	CHECK(nose.y > 0);
	CHECK(tail.y > 0);
	CHECK(nose.x < 0.5);
	CHECK(tail.x > -0.5);
	CHECK(tail.angle < 0);

	// Along the spine the nose is still half a length away: the radius times the angle
	CHECK(nose.angle / 1.4 == doctest::Approx(0.5));
}

TEST_CASE("Splash: the orca is out of sight between two leaps")
{
	CHECK_FALSE(PoseAt((kLeapSeconds + kCycleSeconds) / 2).isLeaping);
}

TEST_CASE("Splash: the animation repeats, also for negative times")
{
	for (const double seconds : { -3.3, 0.4, 1.1, 5.7 }) {
		const Pose pose = PoseAt(seconds);
		const Pose later = PoseAt(seconds + kCycleSeconds);
		CHECK(pose.x == doctest::Approx(later.x));
		CHECK(pose.y == doctest::Approx(later.y));
		CHECK(DropsAt(seconds).size() == DropsAt(seconds + kCycleSeconds).size());
	}
}

TEST_CASE("Splash: drops are only in the air")
{
	for (int step = 0; step < 440; step++) {
		const double seconds = step * 0.01;
		CAPTURE(seconds);
		for (const Drop& drop : DropsAt(seconds)) {
			// A drop that has just left the water can be on the surface
			CHECK(drop.y <= kWaterLine);
			CHECK(drop.opacity >= 0);
			CHECK(drop.opacity <= 1);
			CHECK(drop.radius > 0);
		}
	}
}

TEST_CASE("Splash: drops fly up soon after the orca breaks the surface")
{
	// The first splash starts early in the leap
	double start = 0;
	while (SplashesAt(start).empty() && start < kCycleSeconds)
		start += 0.001;
	CHECK(start < kLeapSeconds / 4);

	const std::vector<Drop> drops = DropsAt(start + 0.2);
	CHECK(std::any_of(drops.begin(), drops.end(), [](const Drop& drop) { return drop.y < kWaterLine - 0.1; }));
}

TEST_CASE("Splash: ripples grow and fade")
{
	// The first ring where the orca comes out, which is on the left
	const auto firstRing = [](double seconds) {
		Ripple found{ 1, 0, 0 };
		for (const Ripple& ripple : RipplesAt(seconds)) {
			if (ripple.x < 0.5 && ripple.radius > found.radius)
				found = ripple;
		}
		return found;
	};
	const Ripple early = firstRing(0.3);
	const Ripple later = firstRing(0.8);
	REQUIRE(early.radius > 0);
	CHECK(later.radius > early.radius);
	CHECK(later.opacity < early.opacity);
}
