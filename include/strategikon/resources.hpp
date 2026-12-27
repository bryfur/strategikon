#pragma once
#include <cstdint>
#include <algorithm>
#include <vector>
namespace strategikon::resources {
inline int64_t mul(int64_t a, int64_t b, int64_t c) { return c == 0 ? 0 : int64_t(static_cast<__int128>(a) * b / c); }
inline int64_t part(int64_t a, int64_t thousandths) { return mul(a, thousandths, 1000); }
template <class T> int64_t sum(const T* v, int n) { int64_t s = 0; for (int i = 0; i < n; ++i) s += v[i]; return s; }

// Freeze capped claims before rounding. Remaining whole units go to the
// largest fractional claims, with equal fractions resolved in input order.
inline int64_t divide(const int64_t* want, const int* weight, int n, int64_t have, int64_t* got) {
    std::fill(got, got + n, 0);
    while (have > 0) {
        int64_t total = 0;
        for (int i = 0; i < n; ++i) if (want[i] > got[i]) total += std::max(1, weight[i]);
        if (!total) break;
        const int64_t pool = have;
        for (int i = 0; i < n; ++i) {
            if (want[i] <= got[i] || want[i] > mul(pool, std::max(1, weight[i]), total)) continue;
            got[i] = want[i];
            have -= got[i];
        }
        if (have != pool) continue;

        struct Claim { int index; int64_t remainder; };
        std::vector<Claim> claims;
        for (int i = 0; i < n; ++i) if (want[i] > got[i]) {
            const auto numerator = static_cast<__int128>(pool) * std::max(1, weight[i]);
            got[i] = int64_t(numerator / total);
            have -= got[i];
            claims.push_back({i, int64_t(numerator % total)});
        }
        std::sort(claims.begin(), claims.end(), [](const Claim& a, const Claim& b) {
            return a.remainder != b.remainder ? a.remainder > b.remainder : a.index < b.index;
        });
        for (int64_t i = 0; i < have; ++i) ++got[claims[std::size_t(i)].index];
        return 0;
    }
    return have;
}
}
