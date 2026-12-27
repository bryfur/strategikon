#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace strategikon {

struct Pool {
    std::int32_t amount;
    std::int32_t reserved = 0;
};

struct Allocation {
    static constexpr std::size_t none = std::size_t(-1);
    std::vector<std::int32_t> amounts;
    std::vector<std::size_t> alternative;
    std::vector<std::int32_t> flows; // row-major, opposite transfers cancel
    std::int64_t moved = 0;         // gross, including transfers later reversed

    std::int32_t flow(std::size_t from, std::size_t to) const {
        return flows[from * amounts.size() + to];
    }
};

// Small sets of pools with nonnegative amounts. value(i, amount) scores adding
// one batch at that level. cost(from, to) scores moving it. Both return
// nonnegative int32 scores. Equal gains prefer the earliest destination,
// then the earliest source. The move budget bounds work even for cyclic policies.
template<class Value, class Cost>
Allocation allocate(const std::vector<Pool>& pools, std::int32_t batch, int budget,
                    std::int32_t friction, Value value, Cost cost) {
    const auto n = pools.size();
    Allocation plan;
    auto& x = plan.amounts;
    for (const auto& pool : pools) x.push_back(pool.amount);
    plan.alternative.assign(n, Allocation::none);
    plan.flows.resize(n * n);
    if (batch <= 0) return plan;

    std::vector<std::int32_t> benefit(n), loss(n);
    for (int step = 0; step < budget; ++step) {
        for (std::size_t i = 0; i < n; ++i) {
            benefit[i] = x[i] <= std::numeric_limits<std::int32_t>::max() - batch ? value(i, x[i]) : 0;
            loss[i] = x[i] >= batch && x[i] - batch >= pools[i].reserved ? value(i, x[i] - batch) : -1;
        }
        auto gain = [&](std::size_t a, std::size_t b) {
            return std::int64_t(benefit[b]) - loss[a] - cost(a, b) - friction;
        };
        std::int64_t best = 0;
        std::size_t from = 0, to = 0;
        for (std::size_t b = 0; b < n; ++b) {
            if (benefit[b] <= friction) continue;
            for (std::size_t a = 0; a < n; ++a) {
                if (a == b || loss[a] < 0) continue;
                if (auto score = gain(a, b); score > best) {
                    best = score;
                    from = a;
                    to = b;
                }
            }
        }
        if (!best) break;

        // Remember the most recent viable competing use of this source.
        std::int64_t second = 0;
        for (std::size_t i = 0; i < n; ++i) {
            if (i == to || i == from || plan.flow(to, i)) continue;
            if (auto score = gain(from, i); score > second) {
                second = score;
                plan.alternative[to] = i;
            }
        }
        x[from] -= batch;
        x[to] += batch;
        plan.moved += batch;
        auto& reverse = plan.flows[to * n + from];
        const auto cancel = std::min(batch, reverse);
        reverse -= cancel;
        plan.flows[from * n + to] += batch - cancel;
    }
    return plan;
}

} // namespace strategikon
