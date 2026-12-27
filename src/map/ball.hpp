// The earth as a ball. Every place is a unit vector from its middle: x to 0 E, y to 90 E on the equator, z to the north pole. The ball has the earth's
// surface (authalic): on it the chart's projection is a few multiplications, and areas are right. shaders/globe.glsl has the same.
#pragma once
#include <algorithm>
#include <cmath>

namespace map {
// The charts lie side by side on one table of map metres: chart k about x = k * kTable, each on a plane of its own (charts[] in world.hpp). Europe is chart 0 and keeps every number it has.
constexpr double kTable = 32768000;                             // metres from one chart to the next
constexpr double east(int chart) { return chart * kTable; }
constexpr int chartOf(double x) { return x < kTable / 2 ? 0 : int((x + kTable / 2) / kTable); }
}  // namespace map

namespace map::ball {

struct Dir { double x = 0, y = 0, z = 0; };
constexpr Dir operator+(Dir a, Dir b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Dir operator-(Dir a, Dir b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Dir operator*(Dir a, double k) { return {a.x * k, a.y * k, a.z * k}; }
constexpr double dot(Dir a, Dir b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Dir cross(Dir a, Dir b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Dir unit(Dir a) { return a * (1 / std::sqrt(dot(a, a))); }

constexpr double kR = 6371007.180918476, kDeg = 3.14159265358979323846 / 180;      // as project() in world.cpp works them out
constexpr double kBulge = 0.00223923;               // how much further from the equator a place is on the earth than on the ball: that x sin 2b
inline Dir at(double lon, double lat) {
    double b = lat * kDeg;
    for (int i = 0; i < 3; ++i) b = lat * kDeg - kBulge * std::sin(2 * b);
    return {std::cos(b) * std::cos(lon * kDeg), std::cos(b) * std::sin(lon * kDeg), std::sin(b)};
}
inline void lonLat(Dir u, double& lon, double& lat) {
    const double b = std::asin(std::clamp(u.z, -1.0, 1.0));
    lon = std::atan2(u.y, u.x) / kDeg, lat = (b + kBulge * std::sin(2 * b)) / kDeg;
}
// The charts' planes. Each holds the whole ball but for the point opposite its middle: of Europe's that lies in the empty South Pacific, of Asia's off Chile.
struct Plane { Dir mid, east, north; double stretch, add; };                                                         // add: metres that its middle lies east of its square's
// The host defines the chart geometry alongside its map data.
extern const Plane kPlanes[];
inline const Plane& planeOf(int chart) { return kPlanes[chart ? 1 : 0]; }
// To metres of the table, on that chart; and back, by x.
inline void toChart(int chart, Dir u, double& x, double& y) {
    const Plane& p = planeOf(chart);
    const double k = kR * std::sqrt(2 / std::max(1e-9, 1 + dot(u, p.mid)));
    x = k * p.stretch * dot(u, p.east), y = k / p.stretch * dot(u, p.north);
    if (chart) x += p.add + map::east(chart);
}
inline void toChart(Dir u, double& x, double& y) { toChart(0, u, x, y); }
inline Dir fromChart(double x, double y) {
    const int chart = chartOf(x);
    const Plane& p = planeOf(chart);
    if (chart) x -= p.add + map::east(chart);
    const double u = x / p.stretch / kR, v = y * p.stretch / kR, r = std::min(3.9999, u * u + v * v), k = std::sqrt(1 - r / 4);
    return unit(p.mid * (1 - r / 2) + p.east * (u * k) + p.north * (v * k));
}
// The same place as another chart has it.
inline void onto(int chart, double& x, double& y) { if (chartOf(x) != chart) toChart(chart, fromChart(x, y), x, y); }
// Metres over the ground.
inline double metres(Dir a, Dir b) { const Dir d = a - b; return 2 * kR * std::asin(std::min(1.0, std::sqrt(dot(d, d)) / 2)); }

// The host supplies coverage tests for its chart boundaries and overlap.
inline bool southern = false;
struct Coverage {
    double west, east, south, north, extensionWest, extensionSouth, fade;
};
extern const Coverage coverage;
inline bool primary(double lon, double lat) {
    return lon > coverage.west && lon < coverage.east && lat > coverage.south && lat < coverage.north;
}
bool charted(double lon, double lat);
double within(double x, double y, double lon, double lat);
bool inner(double lon, double lat);

}  // namespace map::ball
