#pragma once
#include <algorithm>
#include <vector>
#include <cstdint>

namespace strategikon::orders {
// One signature may commit several commands. Observations come from the host,
// so this ledger neither issues orders nor reads hidden simulation state.
struct Assignment {
    enum State { Active, Blocked, Reached, Replaced };
    int command, target, baseline;
    int loss = 0;
    State state = Active;
    int finished = -1;
    int expected = -1, expectedLoss = -1;
    int setback = 0; // last reported obstacle, in the host's vocabulary


    bool live() const { return state == Active || state == Blocked; }
    void observe(State next, int cumulative, int tick = -1) {
        if (!live()) return;
        loss = std::max(loss, cumulative - baseline);
        state = next;
        if (!live()) finished = tick;
    }
};

struct Operation {
    int serial, start;
    std::vector<Assignment> members;
    bool live() const {
        return std::any_of(members.begin(), members.end(), [](const Assignment& a) { return a.live(); });
    }
    // Older saves may have an outcome without a recorded completion time.
    int finished() const {
        int last = -1;
        for (const auto& a : members) {
            if (a.live() || a.finished < 0) return -1;
            last = std::max(last, a.finished);
        }
        return last;
    }
    std::int64_t losses() const {
        std::int64_t total = 0;
        for (const auto& a : members) total += a.loss;
        return total;
    }
    int count(Assignment::State state) const {
        return int(std::count_if(members.begin(), members.end(), [state](const Assignment& a) { return a.state == state; }));
    }
};

inline void supersede(std::vector<Operation>& book, int command, int cumulative, int tick = -1) {
    for (auto& op : book) for (auto& a : op.members)
        if (a.command == command) a.observe(Assignment::Replaced, cumulative, tick);
}
} // namespace strategikon::orders
