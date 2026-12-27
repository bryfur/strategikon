#pragma once
#include "world.hpp"
namespace map {
struct Reader {
    const uint8_t *p, *end;
    template <class T> T get() {
        T v{};
        if (p + sizeof v > end) { p = end + 1; return v; }
        std::memcpy(&v, p, sizeof v), p += sizeof v;
        return v;
    }
    std::string str() {
        auto n = get<uint16_t>();
        if (p + n > end) { p = end + 1; return {}; }
        std::string s(reinterpret_cast<const char*>(p), n);
        p += n;
        return s;
    }
    bool ok() const { return p <= end; }
};
// A table inside a file. It follows data of any length and may begin at an odd place; then it is copied to an even one.
template <class T> static const T* table(const Source& f, uint64_t at, size_t n, std::vector<uint8_t>& room) {
    const uint8_t* p = f.read(at, n * sizeof(T), room);
    if (p && reinterpret_cast<uintptr_t>(p) % alignof(T)) room.assign(p, p + n * sizeof(T)), p = room.data();
    return reinterpret_cast<const T*>(p);
}
struct Filled { double w, s, e, n, x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18; };
const std::vector<Filled>& filled();
}
