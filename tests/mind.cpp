#include <mind/server.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <atomic>
#include <cstdlib>
#include <mutex>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#define SOCKETS 1
#endif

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
#ifdef SOCKETS
// Stands in for the server of the model: the last option of every question gets nearly all the weight. Closes every third connection after its answer.
struct Fake {
    std::string path = "/tmp/mind-test-" + std::to_string(getpid()) + ".sock";
    int fd = -1;
    std::atomic<int> served = 0;
    std::atomic<bool> ends = false;
    std::vector<std::thread> all;
    std::mutex m;
    std::set<int> talks;                            // connections that are open: the other side keeps them so
    Fake() {
        sockaddr_un a{};
        a.sun_family = AF_UNIX, std::snprintf(a.sun_path, sizeof a.sun_path, "%s", path.c_str());
        unlink(path.c_str()), fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) || listen(fd, 8)) std::abort();
        all.emplace_back([this] { for (int c; (c = accept(fd, nullptr, nullptr)) >= 0 && !ends;) all.emplace_back([this, c] { talk(c); }); });
    }
    ~Fake() { ends = true, shutdown(fd, SHUT_RDWR), all[0].join(); { const std::lock_guard<std::mutex> l(m); for (int c : talks) shutdown(c, SHUT_RDWR); } for (std::size_t i = 1; i < all.size(); ++i) all[i].join(); close(fd), unlink(path.c_str()); }
    void end(int c) { const std::lock_guard<std::mutex> l(m); talks.erase(c), shutdown(c, SHUT_RDWR), close(c); }
    void talk(int c) {
        { const std::lock_guard<std::mutex> l(m); talks.insert(c); }
        std::string in;
        for (char b[4096];;) {
            std::size_t h;
            while ((h = in.find("\r\n\r\n")) == std::string::npos) { const auto n = read(c, b, sizeof b); if (n <= 0) return end(c); in.append(b, std::size_t(n)); }
            const std::size_t n = std::strtoul(in.c_str() + in.find("Content-Length:") + 15, nullptr, 10);
            while (in.size() < h + 4 + n) { const auto k = read(c, b, sizeof b); if (k <= 0) return end(c); in.append(b, std::size_t(k)); }
            const std::string ask = in.substr(h + 4, n);
            in.erase(0, h + 4 + n);
            std::string o = "{\"model\": \"fake {\\\"\", \"answers\": {";
            for (int q = 0; ask.find("\"q" + std::to_string(q) + "\":") != std::string::npos; ++q) {
                const std::size_t from = ask.find("\"q" + std::to_string(q) + "\":"), to = ask.find("}}", from);
                int k = 0;
                while (ask.substr(from, to - from).find("\"o" + std::to_string(k) + "\":") != std::string::npos) ++k;
                o += std::string(q ? "," : "") + "\"q" + std::to_string(q) + "\":{\"type\":\"choice\",\"legend\":[1,{\"a\":[]}],\"probabilities\":{";
                for (int i = k; i-- > 0;) o += "\"o" + std::to_string(i) + "\": " + (i == k - 1 ? "9.5e-1" : "0.01") + (i ? ", " : "}}");
            }
            o += "}, \"usage\": {}}";
            const bool last = ++served % 3 == 0;
            char size[32];
            std::snprintf(size, sizeof size, "%zx", o.size() - 10);
            const std::string head = "HTTP/1.1 200 OK\r\n" + std::string(last ? "Connection: close\r\n" : "");
            const std::string all_ = served % 2 ? head + "Content-Length: " + std::to_string(o.size()) + "\r\n\r\n" + o : head + "Transfer-Encoding: chunked\r\n\r\na\r\n" + o.substr(0, 10) + "\r\n" + size + "\r\n" + o.substr(10) + "\r\n0\r\n\r\n";
            if (write(c, all_.data(), all_.size()) < 0 || last) return end(c);
        }
    }
};
#endif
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
        // Somebody else reads it, and answers otherwise: what was under way is as it was answered, and only then his own word counts.
        Game c(std::make_shared<Priors>(), s);
        c.w = a.w;
        check(c.d.load(bytes), "a file is read without a model");
        check(b.d.load(bytes) && b.d.save().size() == bytes.size(), "a file is read");
        for (; t < 12; ++t) a.d.tick(t), b.d.tick(t), c.d.tick(t);
        check(a.w.gold == c.w.gold && a.w.forts == c.w.forts, "answers that were given are in the file");
        struct Busy : Priors { int taken = 0; bool ready(uint64_t) const override { return false; } Reply take(uint64_t) override { return ++taken, Reply{}; } };
        auto busy = std::make_shared<Busy>();
        Game d(busy, s);
        d.d.tick(0);
        check(d.d.save(false).size() && !busy->taken, "a file can be written without waiting for anybody");
        for (; t < 60; ++t) a.d.tick(t), b.d.tick(t);
        check(a.w.gold == b.w.gold && a.w.forts == b.w.forts && a.w.bought == b.w.bought, "and leads to the same game");
    }
    {   // Beside rules: what they find nearly equal the model turns, what they are sure of stands; a list is read both ways; advice is written down and nothing is ordered.
        struct Staff : Mode {
            float gap = 0.5f;
            std::vector<int> done;
            std::vector<float> told;
            bool counsel = false;
            std::string name() const override { return "staff"; }
            void survey(int, std::vector<Matter>& l) const override { l.push_back({3, 1, 1}); }
            void frame(int, uint64_t, Decision& d) const override { d.ask = "Where?", d.trust = 1, d.orders = 2, d.options = {{"left", "", {0, 0}, gap}, {"middle", "", {0, 1}, 0}, {"right", "", {0, 2}, 0}}; }
            Outcome apply(int, const Action& a) override { return done.push_back(a.verb), Outcome{true}; }
            bool advise(int, uint64_t, const Decision&, const std::vector<float>& odds) override { return counsel && (told = odds, true); }
        } staff;
        // It likes the right, and whoever stands first in the list.
        auto model = std::make_shared<Scripted>([](const Request& r) { Reply a; for (auto& q : r.questions) { std::vector<float> o; for (std::size_t i = 0; i < q.options.size(); ++i) o.push_back((q.options[i].first == "right" ? 0.6f : 0.1f) + (i ? 0 : 0.2f)); a.odds.push_back(o); } return a; });
        Director d(model);
        d.add(staff), d.enlist({1, "Coast"});
        d.tick(0), d.tick(1);
        check(staff.done == std::vector<int>{2} && d.journal().back().rules == 0 && !d.journal().back().advice, "the model turns what is nearly equal");
        const auto& o = d.journal().back().odds;
        check(o.size() == 3 && o[2] > o[0] && o[0] > o[1] && std::abs(o[0] + o[1] + o[2] - 1) < 1e-5f, "the mean over two orders");
        staff.gap = 5, d.tick(2), d.tick(3);
        check(staff.done.back() == 0, "and not what the rules are sure of");
        staff.counsel = true;
        const std::size_t n = staff.done.size();
        d.tick(4);
        check(staff.done.size() == n && staff.told.size() == 3 && d.journal().back().advice, "advice is no order");
        Director nobody(std::make_shared<Priors>());
        nobody.add(staff), nobody.enlist({1, "Coast"}), staff.told.clear(), nobody.tick(0), nobody.tick(1);
        check(staff.told.empty() && staff.done.size() == n + 1 && nobody.journal().back().odds.empty(), "without a model there is no advice, and the rules' order is given");
    }
    {   // A slow model does not stop a game that will not wait: the answer counts when it is there, and after some ticks the priors decide.
        struct Slow : Scripted {
            bool there = false;
            int dropped = 0;
            using Scripted::Scripted;
            bool ready(uint64_t) const override { return there; }
            void drop(uint64_t t) override { ++dropped, Scripted::take(t); }
        };
        auto model = std::make_shared<Slow>([](const Request& r) { Reply a; for (auto& q : r.questions) { std::vector<float> o(q.options.size(), 0.1f); o.back() = 0.8f; a.odds.push_back(o); } return a; });
        Settings s;
        s.late = 3;
        Game g(model, s);
        for (Tick t = 0; t < 3; ++t) g.d.tick(t);
        check(g.d.journal().empty(), "it is waited for");
        g.d.tick(4);
        check(model->dropped == 2 && !g.d.journal().empty() && g.d.journal().back().fault == "no answer in time", "and not for ever");
        model->there = true;
        for (Tick t = 5; t < 12; ++t) g.d.tick(t);
        check(!g.d.journal().back().odds.empty(), "and heard when it has caught up");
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
    {   // What would be asked is what is asked, and drafting it asks nobody and changes nothing.
        std::vector<std::string> sent;
        auto model = std::make_shared<Scripted>([&](const Request& r) { sent.push_back(body(r)); return Reply{{}, 0, "nobody"}; });
        Settings s;
        s.budget = 1;
        Game g(model, s);
        Decision d;
        std::vector<std::string> drafts;
        const Mode* const modes[] = {&g.shop, &g.forts, &g.council};
        for (std::size_t m = 0; m < 3; ++m) { std::vector<Matter> l; modes[m]->survey(1, l); for (auto& x : l) if (const Request r = g.d.draft(1, int(m), x.subject, 0, d); !r.questions.empty()) drafts.push_back(body(r)); }
        check(sent.empty() && !drafts.empty(), "a draft asks nobody");
        g.d.tick(0);
        check(!sent.empty() && std::find(drafts.begin(), drafts.end(), sent[0]) != drafts.end(), "and is what is asked then");
    }
    {   // What is sent and what comes back, damaged too.
        Request r{"the \"council\"", {{"gold", "5\n6"}, {"gold", "7"}}, {{"What?", {{"near", "a hill"}}, {{"wait", ""}, {"go", "now"}}}}};
        check(body(r) == "{\"state\":{\"you are\":\"the \\\"council\\\"\",\"gold\":\"5\\n6\",\"gold 2\":\"7\"},\"questions\":{\"q0\":{\"type\":\"choice\",\"instructions\":\"near: a hill\\nWhat?\",\"criteria\":{\"o0\":\"wait\",\"o1\":\"go. now\"}}}}", "a request as JSON");
        Reply a;
        const std::string good = "{\"answers\":{\"q0\":{\"probabilities\":{\"o1\":0.75,\"o0\":0.25}}}}";
        check(read(good, r, a) && a.odds[0] == std::vector<float>{0.25f, 0.75f}, "an answer is read whatever its order");
        Request s{"", {}, {{"Is it so?", {}, {{"We win", ""}, {"We lose", "All of it"}}, true}, {"What?", {}, {{"wait", ""}, {"go", "now"}}}}};
        check(body(s) == "{\"state\":{},\"questions\":{\"q0o0\":{\"type\":\"noul\",\"instructions\":\"Is it so?\\nWe win\"},\"q0o1\":{\"type\":\"noul\",\"instructions\":\"Is it so?\\nWe lose. All of it\"},\"q1\":{\"type\":\"choice\",\"instructions\":\"What?\",\"criteria\":{\"o0\":\"wait\",\"o1\":\"go. now\"}}}}", "statements are asked one by one");
        Reply b;
        check(read("{\"answers\":{\"q0o1\":{\"type\":\"noul\",\"noul\":0.125},\"q1\":{\"probabilities\":{\"o1\":0.75,\"o0\":0.25}},\"q0o0\":{\"noul\":0.5}}}", s, b) && b.odds[0] == std::vector<float>{0.5f, 0.125f} && b.odds[1][1] == 0.75f, "and read");
        check(!read("{\"answers\":{\"q0o1\":{\"noul\":0.125},\"q1\":{\"probabilities\":{\"o1\":0.75,\"o0\":0.25}}}}", s, b), "all of them or none");
        int taken = 0;
        for (std::size_t n = 0; n < good.size(); ++n) { Reply b; taken += read(good.substr(0, n), r, b) || !b.odds.empty(); }
        check(!taken, "no part of an answer passes for one");
        check(!read("{\"error\":{\"code\":503,\"message\":\"loading\"}}", r, a) && a.fault == "loading", "an error is told");
    }
#ifdef SOCKETS
    {   // Over a socket, by several connections, and on without it.
        auto fake = std::make_unique<Fake>();
        Service s;
        s.address = fake->path, s.patience = 3000;
        Game g(serve(s), {});
        for (Tick t = 0; t < 30; ++t) g.d.tick(t);
        const auto& j = g.d.journal();
        check(g.w.forts[1][2] > 0 && !g.w.forts[1][1] && std::all_of(j.begin(), j.end(), [](auto& e) { return e.fault.empty(); }), "the model's word holds, not the priors'");
        fake.reset();
        for (Tick t = 30; t < 50; ++t) g.d.tick(t);
        check(g.w.forts[1][1] > 0 && !g.d.journal().back().fault.empty(), "when it is gone the priors decide");
    }
    {   // Who ends the game is not kept waiting: neither by one that hears and does not answer, nor by one that is still being loaded.
        auto ends = [](Service s) {
            auto m = serve(s);
            m->submit(1, {"", {}, {{"What?", {}, {{"wait", ""}, {"go", "now"}}}}});
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            const auto t = std::chrono::steady_clock::now();
            m.reset();
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
        };
        Service deaf, slow;
        sockaddr_un u{};
        u.sun_family = AF_UNIX;
        std::snprintf(u.sun_path, sizeof u.sun_path, "/tmp/mind-deaf-%d.sock", int(getpid()));
        unlink(u.sun_path);
        const int ear = socket(AF_UNIX, SOCK_STREAM, 0);
        check(!bind(ear, reinterpret_cast<sockaddr*>(&u), sizeof u) && !listen(ear, 4), "somebody listens");
        deaf.address = u.sun_path;
        check(ends(deaf) < 1, "the end does not wait for an answer");
        close(ear), unlink(u.sun_path);
        slow.address = "/tmp/mind-nobody-" + std::to_string(getpid()) + ".sock", slow.command = {"sleep", "60"};
        check(ends(slow) < 2, "nor for a model that is being loaded");
    }
#endif
    std::printf(failed ? "%d failed\n" : "ok\n", failed);
    return failed != 0;
}
