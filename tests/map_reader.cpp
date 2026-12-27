#include <map/world_io.hpp>
#include <array>
#include <limits>

int main() {
    std::array<uint8_t, 5> bytes{};
    const uint16_t length = 3;
    std::memcpy(bytes.data(), &length, sizeof length);
    for (size_t n = 0; n <= bytes.size(); ++n) {
        map::Reader r{bytes.data(), bytes.data() + n};
        const auto text = r.str();
        if (r.ok() != (n == bytes.size()) || (r.ok() && text.size() != length)) return 1;
        if (r.get<uint64_t>() || r.ok() || r.p > r.end || r.require(0)) return 2;
    }
    map::Reader r{bytes.data(), bytes.data() + bytes.size()};
    return r.require(std::numeric_limits<size_t>::max(), 8);
}
