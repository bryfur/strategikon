#include "mind.hpp"
#include <algorithm>
#include <cmath>

namespace mind {
namespace {
constexpr int kDeep = 6;                            // questions that may follow from one another
constexpr float kNew = 0.25f;                       // what a matter weighs on the tick on which it falls due

int best(const std::vector<Option>& o) {
    int k = o.empty() ? -1 : 0;
    for (std::size_t i = 1; i < o.size(); ++i) if (o[i].prior > o[std::size_t(k)].prior) k = int(i);
    return k;
}
uint64_t mix(uint64_t h, uint64_t v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); h *= 0xff51afd7ed558ccdull; return h ^ h >> 33; }
}  // namespace

void Priors::submit(uint64_t ticket, Request r) {
    Reply a;
    for (auto& q : r.questions) {
        std::vector<float> odds(q.priors.size());
        if (!odds.empty()) odds[std::size_t(std::max_element(q.priors.begin(), q.priors.end()) - q.priors.begin())] = 1;
        a.odds.push_back(std::move(odds));
    }
    ready_[ticket] = std::move(a);
}
Reply Priors::take(uint64_t ticket) { Reply r = std::move(ready_[ticket]); ready_.erase(ticket); return r; }

int Director::add(Mode& m) { modes_.push_back(&m), names_.push_back(m.name()); return int(modes_.size()) - 1; }
void Director::enlist(Actor a) {
    for (auto& o : actors_) if (o.id == a.id) { o = std::move(a); return; }
    desks_[a.id];
    actors_.push_back(std::move(a));
}
void Director::dismiss(int actor) {
    if (const auto d = desks_.find(actor); d != desks_.end()) { for (auto& r : d->second.rounds) model_->take(r.ticket); desks_.erase(d); }
    std::erase_if(actors_, [&](auto& a) { return a.id == actor; });
}
void Director::wake(int actor, int mode, uint64_t subject, float urgency) {
    if (const auto d = desks_.find(actor); d != desks_.end()) { float& u = d->second.woken[{mode, subject}]; u = std::max(u, urgency); }
}
std::string Director::intent(int actor, int mode) const {
    const auto d = desks_.find(actor);
    if (d == desks_.end()) return "";
    const auto i = d->second.intents.find(mode);
    return i == d->second.intents.end() ? "" : i->second;
}

void Director::tick(Tick now) {
    if (now <= now_) return;
    now_ = now;
    const std::vector<Actor> all = actors_;         // a mode may dismiss somebody while it carries out an order
    for (auto& a : all) {
        std::vector<Round> due;
        if (const auto d = desks_.find(a.id); d != desks_.end()) {
            auto& r = d->second.rounds;
            const auto k = std::stable_partition(r.begin(), r.end(), [&](auto& x) { return x.due > now; });
            due.assign(std::make_move_iterator(k), std::make_move_iterator(r.end())), r.erase(k, r.end());
        }
        for (auto& r : due) if (const auto d = desks_.find(a.id); d != desks_.end()) settle(a, d->second, std::move(r)); else model_->take(r.ticket);
    }
    if (now % std::max<Tick>(1, settings.every)) return;
    for (auto& a : all) if (const auto d = desks_.find(a.id); d != desks_.end()) open(a, d->second);
}

int Director::choose(const Actor& a, const Open& q, const std::vector<float>& odds, Tick asked, std::size_t place) const {
    const auto& o = q.decision.options;
    if (odds.size() != o.size()) return best(o);
    int k = int(std::max_element(odds.begin(), odds.end()) - odds.begin());
    const int pass = q.decision.pass;
    const bool acts = pass >= 0 && std::size_t(pass) < odds.size() && odds.size() > 1 && odds[std::size_t(pass)] <= 0.5f;
    if (acts && k == pass) { k = pass ? 0 : 1; for (std::size_t i = 0; i < odds.size(); ++i) if (int(i) != pass && odds[i] > odds[std::size_t(k)]) k = int(i); }
    if (settings.variety <= 0 || (k == pass && !acts)) return k;
    std::vector<double> w(odds.size());
    double all = 0;
    for (std::size_t i = 0; i < odds.size(); ++i) all += w[i] = acts && int(i) == pass ? 0 : std::pow(std::max(0.0, double(odds[i])), 1.0 / double(settings.variety));
    if (!(all > 0)) return k;
    double x = double(mix(mix(mix(settings.seed, uint64_t(a.id)), uint64_t(asked)), place) >> 11) * 0x1p-53 * all;
    for (std::size_t i = 0; i < w.size(); ++i) if ((x -= w[i]) < 0) return int(i);
    return k;
}

void Director::settle(const Actor& a, Desk& d, Round r) {
    Reply reply = model_->take(r.ticket);
    std::size_t at = 0;
    for (std::size_t i = 0; i < r.open.size(); ++i) {
        Open& q = r.open[i];
        Entry e;
        if (q.decision.options.size() > 1) { if (at < reply.odds.size()) e.odds = std::move(reply.odds[at]); ++at; }        // the only course needs no model
        e.serial = ++serial_, e.asked = r.asked, e.held = now_, e.actor = a.id, e.mode = q.key.mode, e.subject = q.key.subject, e.ms = reply.ms, e.fault = reply.fault, e.state = r.state;
        e.pick = choose(a, q, e.odds, r.asked, i);
        const Option taken = q.decision.options[std::size_t(e.pick)];
        Mode& m = *modes_[std::size_t(q.key.mode)];
        if (taken.further && q.depth < kDeep) {
            Open next{q.key, {}, q.depth + 1};
            m.refine(a.id, taken.action, next.decision);
            e.outcome.done = !next.decision.options.empty(), e.outcome.note = e.outcome.done ? "" : "there is no way to do it";
            if (e.outcome.done) d.follow.push_back(std::move(next));
        } else {
            e.outcome = m.apply(a.id, taken.action);
            if (!desks_.count(a.id)) return;        // it was dismissed by its own order
            if (!e.outcome.intent.empty()) d.intents[q.key.mode] = e.outcome.intent;
            if (e.outcome.rest > 0) d.next[q.key] = now_ + e.outcome.rest;
            if (e.outcome.done && e.pick != q.decision.pass) {
                d.recent.push_back({now_, q.key.mode, taken.label + (e.outcome.note.empty() ? "" : ": " + e.outcome.note)});
                if (d.recent.size() > std::size_t(std::max(0, settings.recall))) d.recent.erase(d.recent.begin());
            }
        }
        e.decision = std::move(q.decision);
        journal_.push_back(std::move(e));
        if (heard) heard(journal_.back());
        if (journal_.size() > settings.journal) journal_.pop_front();
    }
}

// From what never changes to what changes every tick: a model that keeps what it has read has to read only the end again.
std::vector<Fact> Director::state(const Actor& a, const Desk& d) const {
    std::vector<Fact> s;
    if (!a.character.empty()) s.push_back({"character", a.character});
    Briefing b;
    for (auto* m : modes_) m->brief(a.id, b);
    auto put_ = [&](Pace p) { for (auto& f : b.facts[std::size_t(p)]) if (!f.text.empty()) s.push_back(std::move(f)); };
    put_(Pace::Lasting);
    for (auto& [mode, text] : d.intents) s.push_back({"our aim, " + names_[std::size_t(mode)], text});
    put_(Pace::Slow);
    s.push_back({"date", date(now_)});
    put_(Pace::Quick);
    std::string last;
    for (auto& r : d.recent) last += (last.empty() ? "" : "; ") + date(r.tick) + ", " + names_[std::size_t(r.mode)] + ": " + r.text;
    if (!last.empty()) s.push_back({"our last orders", last});
    return s;
}

void Director::open(const Actor& a, Desk& d) {
    struct Due { Key key; Tick every; float weight; };
    std::vector<std::vector<Due>> lanes(modes_.size());
    std::vector<Matter> all;
    std::map<Key, Tick> known;
    auto busy = [&](const Key& k) {
        for (auto& r : d.rounds) for (auto& q : r.open) if (q.key == k) return true;
        return std::any_of(d.follow.begin(), d.follow.end(), [&](auto& q) { return q.key == k; });
    };
    for (std::size_t m = 0; m < modes_.size(); ++m) {
        all.clear(), modes_[m]->survey(a.id, all);
        for (auto& x : all) {
            const Key key{int32_t(m), x.subject};
            const Tick every = std::max<Tick>(1, x.every);
            const auto n = d.next.find(key);
            const auto w = d.woken.find(key);
            const Tick at = n == d.next.end() ? now_ : n->second;
            known[key] = at;
            if ((at > now_ && w == d.woken.end()) || busy(key)) continue;
            const float late = kNew + float(std::max<Tick>(0, now_ - at)) / float(every);
            lanes[m].push_back({key, every, x.urgency * late + (w == d.woken.end() ? 0 : w->second)});
        }
        std::stable_sort(lanes[m].begin(), lanes[m].end(), [](auto& x, auto& y) { return x.weight > y.weight; });
    }
    d.next = std::move(known);                      // what is no longer surveyed is forgotten
    std::erase_if(d.woken, [&](auto& w) { return !d.next.count(w.first); });
    // What follows from an answer comes first, then the most pressing matter of each mode, then whatever presses most. Where there is less room than modes, they take turns: a mode
    // with a hundred quick matters would else keep one with a single slow one waiting for ever.
    Round r;
    const std::size_t budget = std::size_t(std::max(1, settings.budget));
    while (!d.follow.empty() && r.open.size() < budget) r.open.push_back(std::move(d.follow.front())), d.follow.erase(d.follow.begin());
    std::vector<Due> order, rest;
    for (auto& l : lanes) for (std::size_t i = 0; i < l.size(); ++i) (i ? rest : order).push_back(l[i]);
    auto heavier = [](auto& x, auto& y) { return x.weight > y.weight; };
    auto turn = [&](const Due& x) { const auto i = d.served.find(x.key.mode); return std::pair{!d.woken.count(x.key), i == d.served.end() ? Tick(-1) : i->second}; };
    std::stable_sort(order.begin(), order.end(), [&](auto& x, auto& y) { return turn(x) < turn(y); }), std::stable_sort(rest.begin(), rest.end(), heavier);
    order.insert(order.end(), rest.begin(), rest.end());
    for (auto& x : order) {
        if (r.open.size() >= budget) break;
        Open q{x.key, {}, 0};
        modes_[std::size_t(x.key.mode)]->frame(a.id, x.key.subject, q.decision);
        d.next[x.key] = now_ + x.every, d.woken.erase(x.key);
        if (!q.decision.options.empty()) d.served[x.key.mode] = now_, r.open.push_back(std::move(q));
    }
    if (r.open.empty()) return;
    for (auto& q : r.open) {
        auto& o = q.decision.options;
        if (o.size() > kMost) {                     // the lowest priors go, the others keep their order
            std::vector<float> p;
            for (auto& x : o) p.push_back(x.prior);
            std::nth_element(p.begin(), p.begin() + long(kMost) - 1, p.end(), std::greater<>());
            const float floor = p[kMost - 1];
            std::size_t above = 0;
            for (auto& x : o) above += x.prior > floor;
            std::size_t level = kMost - above;
            std::vector<Option> kept;
            int pass = -1;
            for (std::size_t i = 0; i < o.size(); ++i) if (o[i].prior > floor || (o[i].prior == floor && level && level--)) { if (int(i) == q.decision.pass) pass = int(kept.size()); kept.push_back(std::move(o[i])); }
            o = std::move(kept), q.decision.pass = pass;
        }
        for (auto& x : o) x.action.mode = q.key.mode;
    }
    r.ticket = ++ticket_, r.asked = now_, r.due = now_ + std::max<Tick>(1, settings.latency), r.state = state(a, d);
    put(a, r);
    d.rounds.push_back(std::move(r));
}

void Director::put(const Actor& a, const Round& r) {
    Request q;
    q.who = a.role.empty() ? a.name : a.role, q.state = r.state;
    for (auto& o : r.open) if (o.decision.options.size() > 1) {
        Question x{o.decision.ask, o.decision.facts, {}, {}};
        for (auto& y : o.decision.options) x.options.push_back({y.label, y.detail}), x.priors.push_back(y.prior);
        q.questions.push_back(std::move(x));
    }
    model_->submit(r.ticket, std::move(q));
}

// ---- To a file and back ------------------------------------------------------------------------------------------
template <class A> void Director::visit(A& a) {
    auto facts = [&](std::vector<Fact>& l) { a.list(l, [&](Fact& f) { a.text(f.name), a.text(f.text); }); };
    auto key = [&](Key& k) { a.number(k.mode), a.number(k.subject); if (k.mode < 0 || std::size_t(k.mode) >= modes_.size()) a.ok = false, k.mode = 0; };
    auto open = [&](Open& q) {
        key(q.key), a.number(q.depth), a.text(q.decision.ask), facts(q.decision.facts), a.number(q.decision.pass);
        a.list(q.decision.options, [&](Option& o) { a.text(o.label), a.text(o.detail), a.number(o.action.mode), a.number(o.action.verb); for (auto& v : o.action.args) a.number(v); a.number(o.prior), a.number(o.further); });
        if (q.decision.options.empty()) a.ok = false;
    };
    auto pairs = [&](auto& m, auto one) {           // a map as a list of its entries
        std::vector<std::pair<typename std::decay_t<decltype(m)>::key_type, typename std::decay_t<decltype(m)>::mapped_type>> l(m.begin(), m.end());
        a.list(l, [&](auto& e) { one(e.first, e.second); });
        if constexpr (A::reading) { m.clear(); for (auto& e : l) m.insert(std::move(e)); }
    };
    a.number(ticket_), a.number(serial_), a.number(now_);
    pairs(desks_, [&](int& id, Desk& d) {
        a.number(id);
        pairs(d.next, [&](Key& k, Tick& t) { key(k), a.number(t); });
        pairs(d.woken, [&](Key& k, float& u) { key(k), a.number(u); });
        pairs(d.intents, [&](int32_t& m, std::string& t) { a.number(m), a.text(t); if (m < 0 || std::size_t(m) >= modes_.size()) a.ok = false, m = 0; });
        pairs(d.served, [&](int32_t& m, Tick& t) { a.number(m), a.number(t); });
        a.list(d.recent, [&](Memory& m) { a.number(m.tick), a.number(m.mode), a.text(m.text); if (m.mode < 0 || std::size_t(m.mode) >= modes_.size()) a.ok = false, m.mode = 0; });
        a.list(d.follow, open);
        a.list(d.rounds, [&](Round& r) { a.number(r.ticket), a.number(r.asked), a.number(r.due), facts(r.state), a.list(r.open, open); });
    });
}
std::vector<uint8_t> Director::save() const {
    strategikon::archive::Writer w;
    const_cast<Director*>(this)->visit(w);
    return w.out;
}
bool Director::load(const std::vector<uint8_t>& bytes) {
    Director d(model_, settings);
    d.modes_ = modes_, d.names_ = names_;
    strategikon::archive::Reader r(bytes.data(), bytes.data() + bytes.size());
    d.visit(r);
    if (!r.ok || r.p != r.end || d.desks_.size() != actors_.size()) return false;
    for (auto& a : actors_) if (!d.desks_.count(a.id)) return false;
    for (auto& [id, k] : desks_) for (auto& x : k.rounds) model_->take(x.ticket);
    const uint64_t first = std::max(ticket_, d.ticket_);
    desks_ = std::move(d.desks_), serial_ = d.serial_, now_ = d.now_, ticket_ = first, journal_.clear();
    for (auto& a : actors_) for (auto& x : desks_[a.id].rounds) x.ticket = ++ticket_, put(a, x);
    return true;
}
}  // namespace mind
