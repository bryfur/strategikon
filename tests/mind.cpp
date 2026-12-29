#include <mind/mind.hpp>
#include <algorithm>
#include <cstdio>
#include <set>

using namespace mind;
namespace {
int failed = 0;
void check(bool ok, const char* what) { if (!ok) ++failed, std::printf("FAIL  %s\n", what); }

// One purse per actor. A shop buys with it, a fort asks where and how much, a council states an aim.
struct World { std::map<int, int> gold{{1, 10}, {2, 10}}, bought; std::map<int, std::array<int, 3>> forts; int refused = 0; };
struct Shop : Mode {
    World& w;
    int stalls;
    explicit Shop(World& x, int n) : w(x), stalls(n) {}
    std::string name() const override { return "shop"; }
    void brief(int a, Briefing& b) const override { b.tell(Pace::Quick, "gold", std::to_string(w.gold.at(a))), b.tell(Pace::Lasting, "law", "nobody lends"); }
    void survey(int, std::vector<Matter>& l) const override { for (int i = 0; i < stalls; ++i) l.push_back({uint64_t(i), 4, 1}); }
    void frame(int, uint64_t s, Decision& d) const override {
        d.ask = "What do we buy at stall " + std::to_string(s) + "?", d.pass = 1;
        d.options = {{"cloth", "costs 4", {0, 1, {int64_t(s), 4}}, 1}, {"nothing", "", {}, 0}};
    }
    Outcome apply(int a, const Action& x) override {
        if (!x.verb) return {true, ""};
        if (w.gold[a] < x.args[1]) return ++w.refused, Outcome{};
        return w.gold[a] -= int(x.args[1]), ++w.bought[a], Outcome{true, "paid"};
    }
};
struct Forts : Mode {
    World& w;
    explicit Forts(World& x) : w(x) {}
    std::string name() const override { return "forts"; }
    void survey(int, std::vector<Matter>& l) const override { l.push_back({7, 5, 1}); }
    void frame(int, uint64_t, Decision& d) const override { d.ask = "Where do we build?"; for (int i = 0; i < 3; ++i) d.options.push_back({"hill " + std::to_string(i), "", {0, 1, {i}}, float(i == 1), true}); }
    void refine(int, const Action& x, Decision& d) const override { d.ask = "How many towers?"; for (int n : {1, 2}) d.options.push_back({std::to_string(n), "", {0, 2, {x.args[0], n}}, float(n)}); }
    Outcome apply(int a, const Action& x) override { return w.forts[a][std::size_t(x.args[0])] += int(x.args[1]), Outcome{x.verb == 2, "", "", 0}; }
};
struct Council : Mode {
    std::string name() const override { return "council"; }
    void survey(int, std::vector<Matter>& l) const override { l.push_back({0, 50, 1}); }
    void frame(int, uint64_t, Decision& d) const override { d.options = {{"trade", "", {0, 1}, 1}}; }
    Outcome apply(int, const Action&) override { return {true, "", "grow rich by trade"}; }
};
struct Game {
    World w;
    Shop shop;
    Forts forts{w};
    Council council;
    Director d;
    Game(std::shared_ptr<Model> m, Settings s, int stalls = 3) : shop(w, stalls), d(std::move(m), std::move(s)) { d.add(shop), d.add(forts), d.add(council), d.enlist({1, "Coast", "the council of Coast", "patient"}), d.enlist({2, "Hills"}); }
};
}  // namespace

int main() {
    {   // Each mode has its turn although one of them alone would fill the budget.
        Settings s;
        s.budget = 3;
        Game g(std::make_shared<Priors>(), s, 40);
        for (Tick t = 0; t < 4; ++t) g.d.tick(t);
        check(g.w.forts[1][1] == 2 && !g.w.forts[1][0], "a place and a number, one after the other");
        check(g.d.intent(1, 2) == "grow rich by trade", "the aim stands");
        check(g.w.bought[1] == 2 && g.w.gold[1] == 2 && g.w.refused > 0, "orders of one tick cannot spend the same gold twice");
        check(g.d.journal().size() && std::all_of(g.d.journal().begin(), g.d.journal().end(), [](auto& e) { return e.held == e.asked + 1; }), "an answer holds one tick later");
    }
    {   // What it is told: lasting facts first, then aims, then the numbers of the day.
        std::vector<Request> asked;
        auto model = std::make_shared<Scripted>([&](const Request& r) { asked.push_back(r); Reply a; for (auto& q : r.questions) { std::vector<float> o(q.options.size(), 0.1f); o.back() = 0.45f; a.odds.push_back(o); } return a; });
        Game g(model, {});
        for (Tick t = 0; t < 6; ++t) g.d.tick(t);
        std::vector<std::string> names;
        for (auto& r : asked) if (r.who == "the council of Coast") { names.clear(); for (auto& f : r.state) names.push_back(f.name); }
        check(names == std::vector<std::string>{"character", "law", "our aim, council", "date", "gold", "our last orders"}, "the order of a briefing");
        check(asked[0].questions.size() == 4, "one request for a round, without the question that has one answer");
        check(g.w.bought[1] > 0, "to pass takes more than half of the weight");
    }
    {   // An urgent matter goes before those that have waited longer; and only one that exists.
        Settings s;
        s.budget = 1;
        Game g(std::make_shared<Priors>(), s, 30);
        for (Tick t = 0; t < 8; ++t) g.d.tick(t);
        g.d.wake(1, 0, 29), g.d.wake(1, 0, 999);
        g.d.tick(8), g.d.tick(9);
        const auto& j = g.d.journal();
        check(std::any_of(j.begin(), j.end(), [](auto& e) { return e.actor == 1 && e.asked == 8 && e.subject == 29; }), "what is woken is asked at once");
        std::set<int> modes;
        for (auto& e : j) if (e.actor == 1) modes.insert(e.mode);
        check(modes.size() == 3, "with one question a tick every mode has had its turn");
    }
    {   // Saved in the middle of a round it goes on as if nothing had been, and a damaged file changes nothing.
        Settings s;
        s.budget = 2, s.latency = 3, s.variety = 1;
        auto model = [] { return std::make_shared<Scripted>([](const Request& r) { Reply a; for (auto& q : r.questions) { std::vector<float> o; for (auto& x : q.options) o.push_back(1.0f + float(x.first.size() % 3)); a.odds.push_back(o); } return a; }); };
        Game a(model(), s), b(model(), s);
        Tick t = 0;
        for (; t < 10; ++t) a.d.tick(t);
        const auto bytes = a.d.save();
        b.w = a.w;
        auto cut = bytes;
        cut.resize(cut.size() / 2);
        check(!b.d.load(cut), "half a file is refused");
        check(b.d.load(bytes) && b.d.save().size() == bytes.size(), "a file is read");
        for (; t < 60; ++t) a.d.tick(t), b.d.tick(t);
        check(a.w.gold == b.w.gold && a.w.forts == b.w.forts && a.w.bought == b.w.bought, "and leads to the same game");
    }
    {   // A model that fails leaves the choice to the priors; somebody who is gone is asked no more.
        auto model = std::make_shared<Scripted>([](const Request&) { return Reply{{}, 0, "no connection"}; });
        Game g(model, {});
        for (Tick t = 0; t < 3; ++t) g.d.tick(t);
        check(g.w.forts[2][1] == 2 && g.d.journal().back().fault == "no connection", "without an answer the priors decide");
        g.d.dismiss(2);
        const auto n = g.w.forts[2][1];
        for (Tick t = 3; t < 20; ++t) g.d.tick(t);
        check(g.w.forts[2][1] == n && g.d.actors().size() == 1, "whoever is dismissed orders nothing");
    }
    std::printf(failed ? "%d failed\n" : "ok\n", failed);
    return failed != 0;
}
