#pragma once
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace strategikon::production {
// Hosts assign dense resource indices. Capacity is measured in batches for
// this tick. A resource may occur once per side (e.g. a reusable catalyst).
struct Amount { std::size_t resource; int64_t units; };
struct Recipe {
    int64_t capacity;
    std::vector<Amount> inputs, outputs;
};
struct Result {
    bool valid;
    int64_t batches;
};

// Limit a production line by a single stock, using integer accounting.
// Industrial equipment is recorded in thousandths, whole batches use 1.
inline bool constrain(int64_t& count, int64_t have, int64_t each, int64_t scale = 1) {
    if (each <= 0 || scale <= 0 || static_cast<__int128>(count) * each / scale <= have) return false;
    count = int64_t(static_cast<__int128>(have) * scale / each);
    return true;
}

// A failed transaction never changes stock. A valid but starved line
// completes zero batches. Call in priority order to allow same-tick chains.
inline Result run(std::span<int64_t> stock, const Recipe& recipe) {
    if (recipe.capacity < 0 || recipe.outputs.empty()) return {false, 0};
    auto valid = [&](const std::vector<Amount>& side) {
        for (std::size_t i = 0; i < side.size(); ++i) {
            const auto [id, units] = side[i];
            if (id >= stock.size() || units <= 0 || stock[id] < 0) return false;
            for (std::size_t j = 0; j < i; ++j) if (side[j].resource == id) return false;
        }
        return true;
    };
    if (!valid(recipe.inputs) || !valid(recipe.outputs)) return {false, 0};
    auto batches = recipe.capacity;
    for (auto [id, units] : recipe.inputs) constrain(batches, stock[id], units);
    for (auto [id, units] : recipe.outputs) {
        auto net = units;
        for (auto input : recipe.inputs) if (input.resource == id) net -= input.units;
        constrain(batches, std::numeric_limits<int64_t>::max() - stock[id], net);
    }
    for (auto [id, units] : recipe.inputs) stock[id] -= units * batches;
    for (auto [id, units] : recipe.outputs) stock[id] += units * batches;
    return {true, batches};
}
}
