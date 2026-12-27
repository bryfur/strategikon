#include "map/ball.hpp"
#include "map/world_io.hpp"
#include <strategikon/time.hpp>

namespace map {
bool World::open(const std::string& terrain, const std::string& vectors, std::string& error) {
    if (!readTerrain(terrain, error)) return false;
    folder = vectors.substr(0, vectors.rfind('/') + 1);
    return readVectors(vectors, error);
}
const Chart charts[kCharts] = {{"prime", 0, 0, 0}, {"opposite", 0, 180, 0}};
namespace ball {
const Plane kPlanes[kCharts] = {
    {{1,0,0}, {0,1,0}, {0,0,1}, 1, 0},
    {{-1,0,0}, {0,-1,0}, {0,0,1}, 1, 0}
};
const Coverage coverage{-35, 35, -33, 39, -35, -33, 200000};
bool charted(double lon, double lat) { return primary(lon, lat); }
bool inner(double lon, double lat) { return std::abs(lon) < 32 && lat > -30 && lat < 36; }
double within(double x, double y, double, double) {
    return std::min(4096000 - std::abs(x - east(1)), 4096000 - std::abs(y - 409600));
}
}
int whose(double lon, double) { return chart() ? chart() : int(openCharts() > 1 && std::abs(lon) > 90); }
const std::vector<Filled>& filled() {
    static const std::vector<Filled> noCorrections;
    return noCorrections;
}
float World::share(int from, int to) const {
    return day_ >= to ? 1.f : day_ < from ? 0.f : float(double(day_) - from + 1) / float(double(to) - from + 1);
}
uint8_t World::quarter(int day) const {
    if (day == kShown) return quarter_;
    return uint8_t(std::clamp(calendar::monthOf(std::clamp(day, 0, 24000)) / 3 + 1, 1, 255));
}
}
