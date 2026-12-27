#pragma once
#include <cstdint>
#include <algorithm>
namespace strategikon::resources {
inline int64_t mul(int64_t a, int64_t b, int64_t c) { return c == 0 ? 0 : int64_t(static_cast<__int128>(a) * b / c); }
inline int64_t part(int64_t a, int64_t thousandths) { return mul(a, thousandths, 1000); }
template <class T> int64_t sum(const T* v, int n) { int64_t s = 0; for (int i = 0; i < n; ++i) s += v[i]; return s; }

// Give out `have` among claims: everyone gets what he asks if it is enough; otherwise by weight, and what one does
// not need goes round again.
inline int64_t divide(const int64_t* want, const int* weight, int n, int64_t have, int64_t* got, int rounds = 6) {
    std::fill(got, got + n, 0);
    for (int round = 0; round < rounds && have > 0; ++round) {
        int64_t w = 0, pool = have;
        for (int i = 0; i < n; ++i) if (got[i] < want[i]) w += std::max(1, weight[i]);
        if (w == 0) break;
        for (int i = 0; i < n; ++i) if (got[i] < want[i]) {
            int64_t g = std::min(want[i] - got[i], mul(pool, std::max(1, weight[i]), w));
            got[i] += g, have -= g;
        }
    }
    return have;
}
}
