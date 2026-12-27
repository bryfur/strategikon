#pragma once
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <utility>
#include <vector>

namespace strategikon {
// A* over a caller-supplied graph. Ties prefer the lower node index.
// A zero estimate gives Dijkstra. The host emits (node, edge cost, direction)
// for each traversable edge and maps directions back to predecessor nodes.
// Working memory for searches. Marks are stamped, so nothing has to be cleared between them.
class Search {
public:
    struct Result { int found, nearest; };
    int direction(int node) const { return from[std::size_t(node)]; }

    template<class Estimate, class Goal, class Edges>
    Result find(std::size_t size, int origin, Estimate estimate, Goal goal, Edges edges,
                float tolerance, std::size_t budget = std::size_t(-1)) {
        start(size);
        set(origin, 0, -1);
        push(estimate(origin), origin);
        int nearest = origin;
        float close = estimate(origin);
        while (!heap.empty() && budget) {
            --budget;
            const auto [score, node] = pop();
            const float cost = g[std::size_t(node)], remaining = estimate(node);
            if (score > cost + remaining + tolerance) continue;
            if (goal(node)) return {node, node};
            if (remaining < close) close = remaining, nearest = node;
            edges(node, [&](int next, float step, int dir) {
                const float total = cost + step;
                if (!better(next, total)) return;
                set(next, total, dir);
                push(total + estimate(next), next);
            });
        }
        return {-1, nearest};
    }
private:
    std::vector<uint32_t> stamp;
    std::vector<float> g;
    std::vector<int8_t> from;
    uint32_t now = 0;
    std::vector<std::pair<float, int>> heap;
    void start(std::size_t n) {
        if (stamp.size() != n) stamp.assign(n, 0), g.resize(n), from.resize(n), now = 0;
        if (!++now) { std::fill(stamp.begin(), stamp.end(), 0); ++now; }
        heap.clear();
    }
    bool better(int c, float v) const { return stamp[std::size_t(c)] != now || v < g[std::size_t(c)]; }
    void set(int c, float v, int d) { stamp[std::size_t(c)] = now, g[std::size_t(c)] = v, from[std::size_t(c)] = int8_t(d); }
    void push(float f, int c) { heap.push_back({-f, -c}), std::push_heap(heap.begin(), heap.end()); }       // smallest first, then lowest square
    std::pair<float, int> pop() { std::pop_heap(heap.begin(), heap.end()); auto v = heap.back(); heap.pop_back(); return {-v.first, -v.second}; }
};
} // namespace strategikon
