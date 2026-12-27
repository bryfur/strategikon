#include "globe.hpp"
#include <algorithm>
#include <cmath>
#include <zstd.h>
namespace map {
bool Globe::read(const Chunk& c, std::vector<uint8_t>& out) const {
    const Picture& v = pictures[c.picture];
    const size_t row = size_t(v.width >> c.level) * v.channels;
    std::vector<uint8_t> room;
    const uint8_t* z = file_ ? file_->read(c.at, c.bytes, room) : nullptr;
    out.resize(row * c.rows);
    if (!z || ZSTD_decompress(out.data(), out.size(), z, c.bytes) != out.size()) return false;
    if (v.name != "area") for (uint32_t y = 0; y < c.rows; ++y) { uint8_t* q = &out[y * row]; for (size_t x = v.channels; x < row; ++x) q[x] = uint8_t(q[x] + q[x - v.channels]); }
    return true;
}

uint16_t Globe::areaAt(double lon, double lat) const {
    if (area.empty()) return 0;
    const int w = 4096, h = 2048, x = int(std::floor((lon + 180) / 360 * w)) & (w - 1), y = std::clamp(int((lat + 90) / 180 * h), 0, h - 1);
    const size_t i = (size_t(y) * w + size_t(x)) * 2;
    const auto a = uint16_t(area[i] | area[i + 1] << 8);
    return a < areas.size() ? a : uint16_t(0);
}

bool Globe::land(double lon, double lat) const {
    if (shore.size() < 2048 * 1024) return false;
    return shore[size_t(std::clamp(int((lat + 90) / 180 * 1024), 0, 1023)) * 2048 + size_t(int(std::floor((lon + 180) / 360 * 2048)) & 2047)] > 127;
}

}
