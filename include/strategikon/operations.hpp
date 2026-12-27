#pragma once
#include <algorithm>
#include <vector>

namespace strategikon::orders {
// One signature may commit several commands. Observations come from the host,
// so this ledger neither issues orders nor reads hidden simulation state.
struct Assignment {
    enum State { Active, Blocked, Reached, Replaced };
    int command, target, baseline;
    int loss = 0;
    State state = Active;

    bool live() const { return state == Active || state == Blocked; }
    void observe(State next, int cumulative) {
        if (!live()) return;
        loss = std::max(loss, cumulative - baseline);
        state = next;
    }
};

struct Operation {
    int serial, start;
    std::vector<Assignment> members;
    bool live() const {
        return std::any_of(members.begin(), members.end(), [](const Assignment& a) { return a.live(); });
    }
    int count(Assignment::State state) const {
        return int(std::count_if(members.begin(), members.end(), [state](const Assignment& a) { return a.state == state; }));
    }
};

inline void supersede(std::vector<Operation>& book, int command, int cumulative) {
    for (auto& op : book) for (auto& a : op.members)
        if (a.command == command) a.observe(Assignment::Replaced, cumulative);
}
} // namespace strategikon::orders
