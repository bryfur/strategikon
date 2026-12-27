#include "map/source.hpp"
#include "map/world.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <unordered_map>
#include <zstd.h>

namespace map {
namespace { constexpr uint8_t Ground = 1; }
// Ground and cover along quays and moles, on tiles fine enough to show them.
void World::shapeHarbours(int level, double X, double Y, Tile& t) const {
    if (level < 12) return;
    const double size = tileSize(level), c = size / kCells, far = 60;
    // What lay in a basin when the land cover's picture was taken, ships and pontoons, shows as islets: water, if under 1.3 ha.
    std::unordered_map<uint64_t, bool> known;
    const double g = tileSize(leaf_) / 512;                     // the stored cover's squares
    auto islet = [&](double x, double y) {
        const auto cx = int64_t(std::floor((x - left) / g)), cy = int64_t(std::floor((y - kY0) / g));
        auto key = [](int64_t i, int64_t j) { return uint64_t(i) << 32 | uint64_t(uint32_t(j)); };
        if (auto it = known.find(key(cx, cy)); it != known.end()) return it->second;
        std::vector<std::pair<int64_t, int64_t>> all{{cx, cy}};
        std::unordered_map<uint64_t, bool> met{{key(cx, cy), true}};
        for (size_t k = 0; k < all.size() && all.size() <= 50; ++k) for (auto [i, j] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
            const int64_t u = all[k].first + i, v = all[k].second + j;
            const double wx = left + (double(u) + 0.5) * g, wy = kY0 + (double(v) + 0.5) * g;
            if (met.try_emplace(key(u, v), true).second && cover(wx, wy) != Water && !(fromQuay(wx, wy, 42) < 0)) all.push_back({u, v});       // a tongue cut off by the water before a quay is an islet too
        }
        const bool small = all.size() <= 50;
        for (auto& [u, v] : all) known[key(u, v)] = small;
        return small;
    };
    for (auto& s : shores_) {
        const double wide = 250;
        if (!s.quay || s.x1 + wide < X || s.y1 + wide < Y || s.x0 - wide > X + size || s.y0 - wide > Y + size) continue;
        const int u0 = std::max(0, int((s.x0 - wide - X) / c)), u1 = std::min(kCoverN - 1, int((s.x1 + wide - X) / c) + 1), v0 = std::max(0, int((s.y0 - wide - Y) / c)), v1 = std::min(kCoverN - 1, int((s.y1 + wide - Y) / c) + 1);
        for (int v = v0; v <= v1; ++v) for (int u = u0; u <= u1; ++u) {
            uint8_t* o = &t.cover[(size_t(v) * kCoverN + size_t(u)) * 2];
            const double x = X + (u - 0.5) * c, y = Y + (v - 0.5) * c;
            if (o[0] == (Water | Water << 4) || ((o[0] & 15) == Water && !o[1])) continue;
            bool land = cover(x, y) != Water;
            if (land && islet(x, y)) land = false;              // and the beach that the finer levels put round it
            else if (!land) for (auto [i, j] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) land |= cover(x + i * g, y + j * g) != Water && !islet(x + i * g, y + j * g);
            if (land) continue;
            for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) t.height[size_t(v + j) * kHeightN + size_t(u + i)] = kSea;
            o[0] = Water | Water << 4, o[1] = 0;
        }
    }
    // Where there is water now, the sea lies flat: no hump where an islet was.
    for (auto& s : shores_) if (s.quay && s.x1 + 250 > X && s.y1 + 250 > Y && s.x0 - 250 < X + size && s.y0 - 250 < Y + size)
        for (int j = 1; j < kHeightN - 1; ++j) for (int i = 1; i < kHeightN - 1; ++i) {
            const double x = X + (i - 1) * c, y = Y + (j - 1) * c;
            if (x < s.x0 - 250 || y < s.y0 - 250 || x > s.x1 + 250 || y > s.y1 + 250) continue;
            auto wet = [&](int u, int v) { return t.cover[(size_t(std::min(v, kCoverN - 1)) * kCoverN + size_t(std::min(u, kCoverN - 1))) * 2] == (Water | Water << 4); };
            uint16_t& h = t.height[size_t(j) * kHeightN + size_t(i)];
            if (h < kSea + 60 && wet(i - 1, j - 1) && wet(i, j - 1) && wet(i - 1, j) && wet(i, j)) h = kSea;
        }
    for (bool quays : {false, true}) {
        // The nearest line decides, so that a pier between two basins has water on both its sides.
        std::vector<float> near;
        for (auto& s : shores_) {
            if (s.quay != quays || s.x1 + far < X || s.y1 + far < Y || s.x0 - far > X + size || s.y0 - far > Y + size) continue;
            if (near.empty()) near.assign(size_t(kHeightN) * kHeightN * 2, 1e9f);
            // Twice: at the corners of the cells, where the heights are, and at their middles, for the cover.
            for (int what = 0; what < 2; ++what) {
                const int n = what ? kCoverN : kHeightN;
                const double at = what ? 0.5 : 1.0;
                auto low = [&](double v, double o) { return std::clamp(int(std::floor((v - far - o) / c + at)), 0, n - 1); };
                auto high = [&](double v, double o) { return std::clamp(int(std::ceil((v + far - o) / c + at)), 0, n - 1); };
                for (int j = low(s.y0, Y); j <= high(s.y1, Y); ++j) for (int i = low(s.x0, X); i <= high(s.x1, X); ++i) {
                    const double x = X + (i - at) * c, y = Y + (j - at) * c;
                    double best = far, side = 0;
                    for (size_t k = 0; k + 3 < s.xy.size(); k += 2) {
                        const double ax = s.xy[k], ay = s.xy[k + 1], dx = s.xy[k + 2] - ax, dy = s.xy[k + 3] - ay, m = dx * dx + dy * dy;
                        if (m < 1) continue;
                        const double u = ((x - ax) * dx + (y - ay) * dy) / m, v = std::clamp(u, 0.0, 1.0), d = std::hypot(x - ax - v * dx, y - ay - v * dy), cross = (dx * (y - ay) - dy * (x - ax)) / std::sqrt(m);
                        if ((u < 0 && k == 0) || (u > 1 && k + 5 >= s.xy.size())) { if (d > (quays ? 1 : 14)) continue; }       // beyond the end of the line
                        // At a corner both pieces are as near: the one it lies more squarely beside says which side it is.
                        if (d < best - 0.01 || (d < best + 0.01 && std::fabs(cross) > std::fabs(side))) best = d, side = cross;
                    }
                    if (best >= far) continue;
                    float& o = near[(size_t(j) * kHeightN + size_t(i)) * 2 + size_t(what)];
                    if (best < std::fabs(o)) o = float(side < 0 ? -best - 1e-3 : best + 1e-3);
                }
            }
        }
        if (near.empty()) continue;
        const float step = float(c), wall = quays ? 2.0f : 0.0f;
        for (int j = 0; j < kHeightN; ++j) for (int i = 0; i < kHeightN; ++i) {
            const float s = near[(size_t(j) * kHeightN + size_t(i)) * 2];
            if (s > 1e8f) continue;
            uint16_t& h = t.height[size_t(j) * kHeightN + size_t(i)];
            if (!quays) { if (std::fabs(s) < 30) h = kSea; continue; }
            if (s < std::max(2.0f, 1.5f * step)) { if (s > -40) h = kSea; continue; }      // the ground rises behind the wall, not before it
            const float k = std::clamp((s - 14) / 40, 0.0f, 1.0f), was = float(h) * kHeightScale + kHeightBase;
            h = uint16_t(std::lround((kPaving + (std::max(was, 1.0f) - kPaving) * k * k * (3 - 2 * k) - kHeightBase) / kHeightScale));
        }
        for (int j = 0; j < kCoverN; ++j) for (int i = 0; i < kCoverN; ++i) {
            const float s = near[(size_t(j) * kHeightN + size_t(i)) * 2 + 1];
            if (s > 1e8f) continue;
            uint8_t* o = &t.cover[(size_t(j) * kCoverN + size_t(i)) * 2];
            const bool wet = quays ? s < std::max(wall, 1.5f * step) && s > -40 : std::fabs(s) < 30;
            if (wet) o[0] = Water | Water << 4, o[1] = 0;
            else if (quays && s > 0 && (s < 34 || (o[0] & 15) == Water)) o[0] = Built | Built << 4, o[1] = 0;
        }
    }
    // Blocks of a fort bring their own bank of earth, made for level ground: a flat place for each, and the slope eased round it.
    for (auto& f : fixtures) {
        if (f.on != Ground || f.x + 45 < X || f.y + 45 < Y || f.x - 45 > X + size || f.y - 45 > Y + size) continue;
        const std::string& m = fixtureModels[f.model];
        if (!m.starts_with("Maginot") || m.starts_with("MaginotRails") || m.starts_with("MaginotWire")) continue;
        const double cs = std::cos(f.turn), sn = std::sin(f.turn), z = height(f.x, f.y);
        for (int j = std::max(0, int((f.y - 45 - Y) / c)); j <= std::min(kHeightN - 1, int((f.y + 45 - Y) / c) + 2); ++j)
            for (int i = std::max(0, int((f.x - 45 - X) / c)); i <= std::min(kHeightN - 1, int((f.x + 45 - X) / c) + 2); ++i) {
                const double dx = X + (i - 1) * c - f.x, dy = Y + (j - 1) * c - f.y, out = std::max(std::fabs(dx * cs + dy * sn) - f.length / 2, std::fabs(-dx * sn + dy * cs) - f.across / 2);
                if (out > 18) continue;
                uint16_t& h = t.height[size_t(j) * kHeightN + size_t(i)];
                const double was = double(h) * kHeightScale + kHeightBase, k = std::clamp((out - 3) / 15, 0.0, 1.0);
                h = uint16_t(std::lround((z + (was - z) * k * k * (3 - 2 * k) - kHeightBase) / kHeightScale));
            }
    }
    // Docks and locks: level ground round them, and a pit where their walls go down.
    for (auto& f : fixtures) {
        const std::string& m = fixtureModels[f.model];
        const bool dock = m.starts_with("DryDock");
        if ((!dock && !m.starts_with("Lock")) || f.x + 160 < X || f.y + 160 < Y || f.x - 160 > X + size || f.y - 160 > Y + size) continue;
        const double cs = std::cos(f.turn), sn = std::sin(f.turn), L = dock ? 88 : 54, B = dock ? 15 : 7, deep = dock ? 11 : 4;      // the pit, half its length and width
        for (int j = std::max(0, int((f.y - 150 - Y) / c)); j <= std::min(kHeightN - 1, int((f.y + 150 - Y) / c) + 2); ++j)
            for (int i = std::max(0, int((f.x - 150 - X) / c)); i <= std::min(kHeightN - 1, int((f.x + 150 - X) / c) + 2); ++i) {
                const double dx = X + (i - 1) * c - f.x, dy = Y + (j - 1) * c - f.y, u = std::fabs(dx * cs + dy * sn), v = std::fabs(-dx * sn + dy * cs), out = std::max(u - f.length / 2, v - f.across / 2);
                if (out > 30) continue;
                uint16_t& h = t.height[size_t(j) * kHeightN + size_t(i)];
                const double was = double(h) * kHeightScale + kHeightBase, k = std::clamp((out - 6) / 24, 0.0, 1.0);
                if (out > 0 && was < 0.6) continue;             // the water before its gate
                h = uint16_t(std::lround(((u < L && v < B ? kPaving - deep : kPaving + (was - kPaving) * k) - kHeightBase) / kHeightScale));
            }
    }
}

namespace {
template <class P> bool holds(const P& p, double x, double y) {
    if (x < p.x0 || y < p.y0 || x > p.x1 || y > p.y1) return false;
    bool in = false;
    for (size_t i = 0, n = p.xy.size() / 2, j = n - 1; i < n; j = i++)
        if ((p.xy[2 * i + 1] > y) != (p.xy[2 * j + 1] > y) && x < (p.xy[2 * j] - p.xy[2 * i]) * (y - p.xy[2 * i + 1]) / (p.xy[2 * j + 1] - p.xy[2 * i + 1]) + p.xy[2 * i]) in = !in;
    return in;
}
}  // namespace
int World::shoreAt(double x, double y) const {
    for (size_t k = patches_.size(); k--;) if (patches_[k].as < kCovers && holds(patches_[k], x, y)) return patches_[k].as;
    return -1;
}
bool World::patchAt(int as, double x, double y) const {
    for (auto& p : patches_) if (p.as == as && holds(p, x, y)) return true;
    return false;
}

// Land stays what it is, but for water in it; sand and sea are made.
void World::shapeShores(int level, double X, double Y, Tile& t) const {
    const double size = tileSize(level), c = size / kCells;
    if (level < 8) return;
    bool any = false;
    for (auto& p : patches_) any |= p.as < kCovers && p.x1 + c > X && p.y1 + c > Y && p.x0 - c < X + size && p.y0 - c < Y + size;
    if (!any) return;
    for (int v = 0; v < kCoverN; ++v) for (int u = 0; u < kCoverN; ++u) {
        const int k = shoreAt(X + (u - 0.5) * c, Y + (v - 0.5) * c);
        uint8_t* o = &t.cover[(size_t(v) * kCoverN + size_t(u)) * 2];
        if (k < 0 || (k == Grass && (o[0] & 15) != Water && (o[0] >> 4 != Water || !o[1]))) continue;
        o[0] = uint8_t(k | k << 4), o[1] = 0;
    }
    for (int j = 0; j < kHeightN; ++j) for (int i = 0; i < kHeightN; ++i) {
        const int k = shoreAt(X + (i - 1) * c, Y + (j - 1) * c);
        if (k < 0) continue;
        uint16_t& h = t.height[size_t(j) * kHeightN + size_t(i)];
        if (k == Water) h = kSea; else h = std::max<uint16_t>(h, uint16_t(kSea + (k == Bare ? 8 : 18)));
    }
}

float World::seaDepth(double x, double y) const {
    float sea = 0;
    if (!deepSide_) return sea;
    const double u = (x - left) / 1000 - 0.5, v = (y - kY0) / 1000 - 0.5, fu = std::floor(u), fv = std::floor(v);
    for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) {
        const double a = fu + i, c = fv + j;
        if (a < 0 || c < 0 || a >= deepSide_ || c >= deepSide_) continue;
        const float q = deep_[size_t(c) * deepSide_ + size_t(a)];
        sea += float((i ? u - fu : 1 - u + fu) * (j ? v - fv : 1 - v + fv)) * q * q / 16;
    }
    return sea;
}

float World::depth(double x, double y) const {
    if (cover(x, y) != Water) {
        // Beside a quay the cover may still show land where the wall is; a river of the network is no wider than its line says.
        for (auto& b : berths) if (std::hypot(b.x - x, b.y - y) < b.length / 2 + 20) return inHarbour(x, y) ? b.depth : 0;
        if (!patches_.empty() && shoreAt(x, y) >= 0) return 0;  // land by data/map/shores_1939.tsv, whatever a river's line says
        float river = 0;
        for (auto& l : rivers(x - 300, y - 300, x + 300, y + 300, 6)) if (const float d = distance(l, x, y); d < l.width / 2) river = std::max(river, riverDepth(l.width));
        return river;
    }
    float sea = seaDepth(x, y);
    // What was dredged: round the berths as deep as they need it, with half a metre to spare.
    for (auto& b : berths) if (std::hypot(b.x - x, b.y - y) < b.length + 250) sea = std::max(sea, b.depth + 0.5f);
    if (sea < 2) for (auto& l : rivers(x - 600, y - 600, x + 600, y + 600, 6)) if (distance(l, x, y) < l.width / 2 + 60) sea = std::max(sea, riverDepth(l.width));
    return std::max(sea, 1.0f);                                 // water of some kind it is
}

bool World::floats(double x, double y, float draught) const { return depth(x, y) > draught + 0.5f; }

// Ours: a brook a knee deep, the Vistula at Warsaw 3 m, the lower Rhine 5 m, no river over 12.
float World::riverDepth(float width) { return std::clamp(0.35f + 0.16f * std::sqrt(width) + 0.0035f * width, 0.3f, 12.0f); }

float World::distance(const Line& l, double x, double y) {
    double best = 1e9;
    for (size_t i = 0; i + 1 < l.size(); ++i) {
        const double ax = l.xy[2 * i], ay = l.xy[2 * i + 1], dx = l.xy[2 * i + 2] - ax, dy = l.xy[2 * i + 3] - ay, m = dx * dx + dy * dy, k = m > 0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / m, 0.0, 1.0) : 0;
        best = std::min(best, std::hypot(x - ax - k * dx, y - ay - k * dy));
    }
    return float(best);
}

double World::fromQuay(double x, double y, double far) const {
    double best = far, side = 1;
    for (auto& s : shores_) if (s.quay && x > s.x0 - far && y > s.y0 - far && x < s.x1 + far && y < s.y1 + far) for (size_t k = 0; k + 3 < s.xy.size(); k += 2) {
        const double ax = s.xy[k], ay = s.xy[k + 1], dx = s.xy[k + 2] - ax, dy = s.xy[k + 3] - ay, m = dx * dx + dy * dy;
        if (m < 1) continue;
        const double v = std::clamp(((x - ax) * dx + (y - ay) * dy) / m, 0.0, 1.0), d = std::hypot(x - ax - v * dx, y - ay - v * dy), cross = (dx * (y - ay) - dy * (x - ax)) / std::sqrt(m);
        if (d < best - 0.01 || (d < best + 0.01 && std::fabs(cross) > std::fabs(side))) best = d, side = cross;
    }
    return best >= far ? far : side < 0 ? -best : best;
}

bool World::inHarbour(double x, double y) const { return fromQuay(x, y, 40) < 0; }

}  // namespace map
