#include <map/world_io.hpp>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>

namespace {
template<class T> void put(std::ostream& file, const T& value) {
    file.write(reinterpret_cast<const char*>(&value), sizeof value);
}
void vectors(uint32_t side) {
    std::ofstream out("fixture.vec", std::ios::binary);
    out.write(strategikon::profile::vectors, 8);
    put(out, uint32_t(0)); // countries
    put(out, uint32_t(0)); // places
    put(out, uint32_t(0)); // lines
    put(out, side);
    const uint8_t grid[] = {0, 1, 1, 2};
    char compressed[128];
    const size_t size = ZSTD_compress(compressed, sizeof compressed, grid, sizeof grid, 1);
    put(out, uint32_t(size));
    out.write(compressed, std::streamsize(size));
}
}

int main() {
    {
        std::ofstream out("fixture.map", std::ios::binary);
        map::Header h{};
        std::memcpy(h.magic, strategikon::profile::terrain, sizeof h.magic);
        h.count = 1;
        h.index = sizeof h;
        put(out, h);
        put(out, map::Entry{});
    }
    std::string error;
    vectors(2);
    {
        auto world = std::make_unique<map::World>();
        if (!world->open("fixture.map", "fixture.vec", error)) return 1;
        if (world->ownerSide != 2 || world->owner != std::vector<uint8_t>{0, 1, 1, 2}) return 2;
    }
    vectors(UINT32_MAX);
    if (std::make_unique<map::World>()->open("fixture.map", "fixture.vec", error)) return 3;
    std::remove("fixture.map");
    std::remove("fixture.vec");
    map::openCharts(2);
    for (double lon : {12., 175.}) {
        double x, y, a, b;
        map::project(lon, 5., x, y);
        map::unproject(x, y, a, b);
        if (std::abs(a - lon) > 1e-5 || std::abs(b - 5.) > 1e-5) return 4;
    }
}
