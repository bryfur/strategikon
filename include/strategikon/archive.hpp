#pragma once
#include "set.hpp"
#include <algorithm>
#include <cstring>
#include <map>
#include <type_traits>
#include <vector>

// Native byte order. Readers and writers must agree on scalar widths and order.
// Each list entry must encode at least one byte. Grids are pre-sized by the caller.
namespace strategikon::archive {
struct Writer {
    std::vector<uint8_t> out;
    static constexpr bool reading = false;
    bool ok = true;
    template <int N, class T> void number(Set<N, T>& s) { visitSet(*this, s); }
    template <class T> void number(T& v) { static_assert(std::is_trivially_copyable_v<T>); auto* p = reinterpret_cast<const uint8_t*>(&v); out.insert(out.end(), p, p + sizeof v); }
    void text(std::string& s) { auto n = uint32_t(s.size()); number(n), out.insert(out.end(), s.begin(), s.end()); }
    // Big grids are mostly long runs of the same value.
    template <class T> void runs(std::vector<T>& v) {
        auto n = uint32_t(v.size());
        number(n);
        for (std::size_t i = 0; i < v.size();) { std::size_t j = i; while (j < v.size() && v[j] == v[i]) ++j; auto k = uint32_t(j - i); number(k), number(v[i]), i = j; }
    }
    template <class T, class F> void list(std::vector<T>& v, F each) { auto n = uint32_t(v.size()); number(n); for (auto& e : v) each(e); }
    void runs2(std::vector<uint8_t>& v) { list(v, [&](uint8_t& b) { number(b); }); }
    void words(std::map<std::string, int32_t>& m) { auto n = uint32_t(m.size()); number(n); for (auto& [k, v] : m) { std::string s = k; text(s), number(v); } }
};
struct Reader {
    Reader(const uint8_t* first, const uint8_t* last) : p(first), end(last) {}
    const uint8_t *p, *end;
    static constexpr bool reading = true;
    bool ok = true;
    template <int N, class T> void number(Set<N, T>& s) { visitSet(*this, s); }
    template <class T> void number(T& v) { if (std::size_t(end - p) < sizeof v) { ok = false, v = T{}; return; } std::memcpy(&v, p, sizeof v), p += sizeof v; }
    void number(bool& v) { uint8_t b = 0; number(b), v = b != 0; }          // a damaged file may have anything there
    void text(std::string& s) { uint32_t n = 0; number(n); if (n > std::size_t(end - p)) { ok = false; return; } s.assign(reinterpret_cast<const char*>(p), n), p += n; }
    template <class T> void runs(std::vector<T>& v) {
        uint32_t n = 0;
        number(n);
        if (n != v.size()) { ok = false; return; }              // another map
        for (std::size_t i = 0; i < n && ok;) { uint32_t k = 0; T x{}; number(k), number(x); if (!k || k > n - i) { ok = false; return; } std::fill_n(v.begin() + std::ptrdiff_t(i), k, x), i += k; }
    }
    template <class T, class F> void list(std::vector<T>& v, F each) { uint32_t n = 0; number(n); if (n > std::size_t(end - p)) { ok = false; return; } v.resize(n); for (auto& e : v) { if (!ok) break; each(e); } }
    void runs2(std::vector<uint8_t>& v) { list(v, [&](uint8_t& b) { number(b); }); }
    void words(std::map<std::string, int32_t>& m) { uint32_t n = 0; number(n); m.clear(); for (; ok && n; --n) { std::string s; int32_t v = 0; text(s), number(v), m[s] = v; } }
};
} // namespace strategikon::archive
