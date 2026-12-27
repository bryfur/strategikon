#include "nation/industry.hpp"
namespace nation {
namespace {
int useOf(const Data& d, const Work& w) { return w.kind == Work::Pieces ? size_t(w.what) < d.designs.size() ? int(d.designs[size_t(w.what)].shop) : int(ForTanks) : w.kind == Work::Store ? int(ForAmmo) : w.kind == Work::Floor ? int(ForBuilding) : -1; }
bool steel(const Work& w) { return w.done < 0 && w.kind >= Work::Pieces && (w.kind != Work::Floor || w.made < w.amount); }
}
// ---- The rules ------------------------------------------------------------------------------------------------
int Economy::start(Work w) {
    const Data& D = *data;
    if (w.kind == Work::Pieces) for (auto& k : works_) if (k.done < 0 && k.kind == w.kind && k.what == w.what) { k.amount += w.amount; return k.id; }      // more of the same is the same order made longer
    if (w.kind == Work::Store) for (auto& k : works_) if (k.done < 0 && k.kind == Work::Store) { k.amount += w.amount; return k.id; }         // and the same tonnes are not counted twice
    if (running() >= kPlaces) return -1;
    w.id = works_.empty() ? 1 : 1 + std::max_element(works_.begin(), works_.end(), [](auto& a, auto& b) { return a.id < b.id; })->id;
    w.begun = day_, w.done = -1, w.made = 0, w.from = 0;
    if (w.kind == Work::Store) for (int64_t s : shells_) w.from += s;
    if (w.kind == Work::Raise) {
        Formation f;
        f.type = int16_t(w.what), f.pattern = int16_t(patternOf(D, w, day_)), f.number = int16_t(++raised_[w.what]), f.since = day_;
        w.formation = int(formations_.size()), formations_.push_back(f);
    } else if (w.kind == Work::Turn) {                          // it is at home already: refit() has been asked by whoever knows where it stands
        if (w.formation < 0 || size_t(w.formation) >= formations_.size()) return -1;
        Formation& f = formations_[size_t(w.formation)];
        if (f.stage != Formation::Refit) return -1;
        f.type = int16_t(w.what), f.pattern = int16_t(patternOf(D, w, day_)), f.number = int16_t(++raised_[w.what]), f.trained = 0;
        // What the new kind does not need goes back: men to those who wait for a division, weapons to the depots.
        const Pattern& to = D.patterns[size_t(f.pattern)];
        if (const int over = f.men - full(to); over > 0) f.men -= over, ready_ += over;
        for (int k = 0; k < kKinds; ++k) handBack(f, k, f.have[k] - int64_t(to.need[k]) * 1000);
    } else w.formation = -1;
    works_.push_back(w), arrange();
    return w.id;
}
void Economy::exchange(int fresh, int64_t most) {
    int64_t n = std::min(most, depot_[fresh]);
    for (int pass = -(1 << 30); n > 0;) {
        int best = -1, from = 1 << 30;
        for (size_t i = 0; i < data->designs.size(); ++i) if (auto& g = data->designs[i]; !g.own && g.kind == data->designs[size_t(fresh)].kind && fielded_[i] > 0 && g.from > pass && g.from < from) from = g.from, best = int(i);
        if (best < 0) return;
        const int64_t m = std::min(n, fielded_[best]);
        fielded_[best] -= m, depot_[best] += m, fielded_[fresh] += m, depot_[fresh] -= m, n -= m, pass = from;
    }
}
bool Economy::armed(const std::vector<int32_t>& mix) {
    size_t n = 0;
    for (size_t i = 0; i < data->designs.size(); ++i) if (data->designs[i].own) policy.mix[i] = n < mix.size() ? mix[n++] : 0;
    arrange();
    return std::all_of(works_.begin(), works_.end(), [&](auto& w) { return w.kind != Work::Pieces || size_t(w.what) < data->designs.size(); });
}
void Economy::stop(int id) {
    for (size_t i = 0; i < works_.size(); ++i) if (works_[i].id == id && works_[i].done < 0) {
        if (works_[i].kind == Work::Turn) return;               // its old weapons are handed in: it has to go through with it
        if (works_[i].kind == Work::Raise) {
            Formation& f = formations_[size_t(works_[i].formation)];
            for (int k = 0; k < kKinds; ++k) handBack(f, k, f.have[k]);
            disband(works_[i].formation);
        }
        // Halls and machines that have their steel are built all the same, and stay with their shop; his place is free.
        if (works_[i].kind == Work::Floor && works_[i].made > 0) works_[i].amount = works_[i].made, works_[i].done = day_, works_[i].promised = Work::kStruck;
        else works_.erase(works_.begin() + long(i));
        return arrange();
    }
}
void Economy::handBack(Formation& f, int kind, int64_t n) {
    n = std::min(n, f.have[kind]);
    for (int pass = 1 << 30; n > 0;) {                          // the newest first, as they were given out
        int best = -1, from = -(1 << 30);
        for (size_t i = 0; i < data->designs.size(); ++i) if (auto& g = data->designs[i]; g.kind == kind && fielded_[i] > 0 && g.from < pass && g.from > from) from = g.from, best = int(i);
        if (best < 0) break;
        const int64_t m = std::min(n, fielded_[best]);
        fielded_[best] -= m, depot_[best] += m, f.have[kind] -= m, n -= m, pass = from;
    }
    f.have[kind] -= std::max<int64_t>(0, n);                    // of these the army has none anywhere: the division never had them either
}
void Economy::rank(int id, int by) {
    std::vector<size_t> open;
    for (size_t i = 0; i < works_.size(); ++i) if (works_[i].done < 0) open.push_back(i);
    for (int k = 0; k < int(open.size()); ++k) if (works_[open[size_t(k)]].id == id) {
        for (const int to = std::clamp(k + by, 0, int(open.size()) - 1), d = to > k ? 1 : -1; k != to; k += d) std::swap(works_[open[size_t(k)]], works_[open[size_t(k + d)]]);
        break;
    }
    arrange();
}
// What is moved for his programmes is one thing: the steel that goes before the others' (twice what the word urgent gives a branch), and the toolmakers who lay out
// the shops anew, who are few. It is divided between those that need it: with three of them three, two and one parts in six. So the first is served best, and every one
// more makes all others slower. The sizes are ours; the steel, the floor and the men are the same as before, and everything else has less of them.
void Economy::arrange() {
    std::fill(std::begin(policy.first), std::end(policy.first), 0);
    int64_t n = 0, k = 0;
    for (auto& w : works_) n += steel(w), w.part = 0;
    if (!n) return;
    const int64_t all = data->get("urgent_share") * 2;
    for (auto& w : works_) if (steel(w)) w.part = int32_t((n - k) * 2000 / (n * (n + 1))), policy.first[useOf(*data, w)] += int(all * w.part / 1000), ++k;
}
int64_t Economy::weight(size_t i) const {
    int64_t more = 0;
    for (auto& w : works_) if (w.kind == Work::Pieces && w.done < 0 && size_t(w.what) == i) {        // the first alone: as much again as two thirds of its whole shop. Ours
        for (size_t k = 0; k < data->designs.size(); ++k) if (data->designs[k].shop == data->designs[i].shop && from(k) <= day_) more += policy.mix[k];
        more = std::max<int64_t>(1, more * 2 / 3 * w.part / 1000);
    }
    return policy.mix[i] + more;
}
void Economy::built(int design, int64_t n) {
    for (auto& w : works_) if (w.kind == Work::Pieces && w.done < 0 && w.what == design) { w.made += n; return; }
}
void Economy::worked() {
    int64_t shells = 0;
    for (int64_t s : shells_) shells += s;
    for (size_t i = 0; i < works_.size(); ++i) {
        Work& w = works_[i];
        if (w.done >= 0) continue;
        bool done = false;
        if (w.kind == Work::Raise || w.kind == Work::Turn) {
            const auto stage = formations_[size_t(w.formation)].stage;
            if (stage == Formation::Gone) { works_.erase(works_.begin() + long(i--)); continue; }
            done = stage == Formation::Field;
        } else if (w.kind == Work::Pieces) done = w.made >= w.amount;
        else if (w.kind == Work::Store) w.made = std::clamp<int64_t>(shells - w.from, 0, w.amount), done = w.made >= w.amount;
        else done = w.made >= w.amount && w.from > 0 && day_ + 1 >= w.from;
        if (done) w.done = day_ + 1;                            // the morning after
    }
}
}
