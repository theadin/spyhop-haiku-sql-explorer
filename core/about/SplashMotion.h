#pragma once

#include <vector>

// The movement of the leaping orca in the About window, as pure maths (app/about/SplashView draws it). In one cycle the
// orca leaps out of the water on the left, arcs over, dives back in on the right and swims under water for a moment. Where
// it breaks the surface there is a splash and ripples, and water drips from its tail while it is in the air.
//
// Everything follows from the time alone, so any moment can be drawn without keeping state. Positions are in parts of the
// picture's side: 0 to 1, with y going down.
namespace spyhop::SplashMotion {

// Seconds for one leap and the swim under water after it
inline constexpr double kCycleSeconds = 2.2;

// The part of the cycle that the leap takes. In the rest the orca is out of sight.
inline constexpr double kLeapFraction = 0.80;

// The height of the calm water surface, from the top
inline constexpr double kWaterLine = 0.74;

// The length of the orca, nose to tail
inline constexpr double kLength = 0.56;

// How much the body arches at the top of the leap: the curvature of its spine per length of the orca. With 1 the spine
// turns by one radian from tail to nose.
inline constexpr double kMaxBend = 1.4;

struct Point {
	double x;
	double y;
};

// The middle of the orca, its heading in radians (0 is nose to the right, negative is nose up), whether it is in its leap,
// and how much its body arches now
struct Pose {
	double x;
	double y;
	double angle;
	bool isLeaping;
	double bend;
};

struct Drop {
	double x;
	double y;
	double radius;
	double opacity;
};

// A ring on the water line
struct Ripple {
	double x;
	double radius;
	double opacity;
};

// The burst of water where the orca breaks the surface: how far along it is, and how big, both from 0 to 1
struct Splash {
	double x;
	double progress;
	double strength;
};

// A point of the bent body, and how far the spine has turned there, in radians
struct BentPoint {
	double x;
	double y;
	double angle;
};

Pose PoseAt(double seconds);

// Bends a point of the orca's shape around its curved spine. The shape has its own units: 1 long, the nose at x = 0.5 and the
// back at negative y. The middle stays where it is, both ends move towards the belly, and lengths along the spine are kept.
BentPoint Bend(double x, double y, double bend);

// The height of the water surface at x: two waves of different length that drift at different speeds
double WaveY(double x, double seconds);

// What is in the air and on the water at a moment
std::vector<Drop> DropsAt(double seconds);
std::vector<Ripple> RipplesAt(double seconds);
std::vector<Splash> SplashesAt(double seconds);

} // namespace spyhop::SplashMotion
