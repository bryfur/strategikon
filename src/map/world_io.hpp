#pragma once
#include "world.hpp"
#include <limits>
namespace map {
struct Reader {
    const uint8_t *p, *end;
    bool valid = true;
    bool require(size_t count, size_t width = 1) {
        if (!valid || !width || count > size_t(end - p) / width) valid = false;
        return valid;
    }
    template <class T> T get() {
        T v{};
        if (!require(sizeof v)) return v;
        std::memcpy(&v, p, sizeof v), p += sizeof v;
        return v;
    }
    std::string str() {
        auto n = get<uint16_t>();
        if (!require(n)) return {};
        std::string s(reinterpret_cast<const char*>(p), n);
        p += n;
        return s;
    }
    bool ok() const { return valid; }
};
// A table inside a file. It follows data of any length and may begin at an odd place; then it is copied to an even one.
template <class T> static const T* table(const Source& f, uint64_t at, size_t n, std::vector<uint8_t>& room) {
    if (n > std::numeric_limits<size_t>::max() / sizeof(T)) return nullptr;
    const uint8_t* p = f.read(at, n * sizeof(T), room);
    if (p && reinterpret_cast<uintptr_t>(p) % alignof(T)) room.assign(p, p + n * sizeof(T)), p = room.data();
    return reinterpret_cast<const T*>(p);
}
struct Filled { double w, s, e, n, x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18; };
const std::vector<Filled>& filled();
}
