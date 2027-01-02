// Merchant ships. Nobody keeps a list of them: how many sail on a route is known, and where the how manieth of them is at any second
// follows from that. What the war does to them is kept: routes that stop, and those that were sunk.
#include <strategikon/time.hpp>
#include "map/weather.hpp"
#include "navy/navy.hpp"
#include <bit>
#include <cmath>
#include <map>

namespace navy {
#ifdef STRATEGIKON_TRADE_PROFILE
#include STRATEGIKON_TRADE_PROFILE
#else
namespace {
std::string flagName(const std::string& name) { return name; }
bool sheltered(const std::string&) { return false; }
bool exemptBasin(const std::string&) { return false; }
int convoyCapacity(bool, int) { return 1000; }
}
#endif
void Navy::sink(const Merchant& m, uint8_t by, Cause c, int second, const std::string& who, int squadron) {
    if (m.route == kTroops) hit(m, c);
    else gone.push_back({m.route, m.number, hour, m.back}), ++traffic[size_t(m.route)].sunk;
    losses.push_back({hour, m.flag, by, Kind::Merchant, m.tons, -1, uint8_t(c)});
    if (squadron >= 0 && charged(squadrons[size_t(squadron)])) { auto& n = fleets[size_t(squadrons[size_t(squadron)].fleet)].count; ++n.merchants, n.tons += m.tons; if (c == Cause::Taken) ++n.stopped; }
    if (m.convoy >= 0 && m.route != kTroops) for (auto& f : fleets) if (f.order.what == Charge::Convoys && f.order.where.has({int32_t(m.x), int32_t(m.y)}) && foes_[by].has(f.nation)) ++f.count.missed;
    // Her wireless says where it happened, and by what.
    if (squadron >= 0 && squadrons[size_t(squadron)].kind == Kind::Submarine) for (size_t n = 1; n < known.size(); ++n) if (known[n].size() > size_t(squadron) && foes_[by].has(n)) { Sight& f = known[n][size_t(squadron)]; f.hour = hour, f.at = {int32_t(m.x), int32_t(m.y)}, f.ships = 1, f.kind = uint8_t(Kind::Submarine), f.flags = 0; }
    const Point at{int32_t(m.x), int32_t(m.y)};
    blows.push_back({c == Cause::Mine ? Blow::Mine : c == Cause::Torpedo ? Blow::Torpedoed : Blow::Hit, int16_t(second), -1, at});
    const std::string flag = m.flag ? flagName(book->nations[m.flag]) : "";
    if (m.route == kTroops) {
        for (auto& v : voyages) if (v.id == m.convoy) {
            const std::string whose = " carrying troops of " + v.what.name, how = c == Cause::Mine ? "sunk by mines " : "sunk by " + who + " ";
            for (auto& n : coming) if (n.nation == m.flag && n.text.find(whose) != std::string::npos && (n.text.find(how) != std::string::npos || (c == Cause::Mine && n.text.find("sunk by a mine ") != std::string::npos))) {        // several of one hour are one report
                n.text = std::to_string((n.text[0] == 'A' ? 1 : std::atoi(n.text.c_str())) + 1) + " ships" + whose + " are " + how + place(n.at);
                return;
            }
            tell(second, at, m.flag, by, 2, "A ship" + whose + " is " + (c == Cause::Mine ? "sunk by a mine " : how) + place(at), squadron);
        }
        return;
    }
    tell(second, at, by, m.flag, 0, "A " + flag + (flag.empty() ? "" : " ") + "ship of " + std::to_string(m.tons / 100 * 100) + " tons " + (m.convoy >= 0 ? "in convoy " : "") + "is " + (c == Cause::Mine ? "sunk by a mine " : (c == Cause::Taken ? "taken by " : "sunk by ") + who + " ") + place(at), squadron);
}

void Navy::tradeRoutes(const Shore& s) {
    for (int n = 0; n < here_; ++n) { foes_[size_t(n)] = s.foes[size_t(n)]; for (int o = 0; o < here_; ++o) if (s.foes[size_t(o)].has(n)) foes_[size_t(n)].add(o); }
    if (book->routes.empty()) return;
    // Every morning what the day has cost the merchant navy of each country, and what its submarines and mines report.
    if (hour % 24 == 7) {
        std::array<std::pair<int, int>, kNations> lost{}, taken{}, bombed{};
        for (size_t i = losses.size(); i-- > 0 && losses[i].hour >= hour - 24;) if (const Loss& l = losses[i]; l.kind == Kind::Merchant) {
            ++lost[l.nation].first, lost[l.nation].second += l.tons;
            if (l.by && l.cause != uint8_t(Cause::Mine)) { auto& t = (l.cause == uint8_t(Cause::Bombs) ? bombed : taken)[l.by]; ++t.first, t.second += l.tons; }
        }
        auto say = [&](int n, const std::pair<int, int>& v, const char* what) { if (v.first) tell(0, kNowhere, uint8_t(n), 0, 1, what + std::to_string(v.first) + (v.first > 1 ? " ships, " : " ship, ") + std::to_string((v.second + 50) / 100 * 100) + " tons", -1, -1, true); };
        for (int n = 1; n < here_; ++n) say(n, lost[size_t(n)], "Our merchant losses since yesterday: "), say(n, taken[size_t(n)], "Sunk by our submarines and raiders since yesterday, by their own count: "), say(n, bombed[size_t(n)], "Sunk at sea by our aircraft since yesterday, by their own count: ");
    }
    if (hour % 24 == 0 || hour == s.first()) {
        std::erase_if(gone, [&](const Gone& g) { return hour - g.hour > 24 * 40; });
        const int month = calendar::dateOf(hour / 24).month - 1;
        // Who is only about to go to war stops nobody's ships yet: Antwerp's for Hamburg were kept away by the Royal Navy on 1 September 1939, two days before Britain was at war.
        std::map<std::pair<int, int>, double> yet;              // [country, basin]: what stands against it there and is not at war with it
        for (int n = 1; n < here_ && size_t(n) < needs_.size(); ++n) if (s.threats[size_t(n)]) for (auto& q : squadrons) if (q.station < 0 && q.home >= 0 && !q.ships.empty() && s.threats[size_t(n)].has(q.nation)) if (const int b = book->basin(book->ports[size_t(q.home)].at); b >= 0) yet[{n, b}] += strength(q);
        for (size_t k = 0; k < book->routes.size(); ++k) {
            const Route& r = book->routes[k];
            Traffic& t = traffic[k];
            int open = 1000;
            Stop why = Stop::None;
            auto stop = [&](int most, Stop w) { if (most < open) open = most, why = w; };
            if (!(r.months >> month & 1)) stop(0, Stop::Ice);
            uint8_t now[2];
            for (int e = 0; e < 2; ++e) now[e] = r.ends[e] < 0 ? uint8_t(0) : holder(s, book->ports[size_t(r.ends[e])]);
            if (now[0] && now[1] && s.enemies(now[0], now[1])) stop(0, Stop::War);
            // A harbour with the enemy's squadrons watching before it.
            for (int e = 0; e < 2; ++e) if (now[e] && s.war(now[e])) for (auto& q : squadrons) if (q.task.order == Order::Block && q.sea() && s.enemies(q.nation, now[e]) && apart(q.task.at, book->ports[size_t(r.ends[e])].at) < 90000) stop(0, Stop::Blockade);
            for (int e = 0; e < 2; ++e) if (now[e] && s.war(now[e])) {
                double worst = 0;
                for (size_t i = 0; i < r.way.size(); i += 3) {
                    const int b = book->basin(r.way[i]);
                    if (b < 0 || needs_.empty() || exemptBasin(book->basins[size_t(b)].name)) continue;
                    double mine = 20;
                    if (now[e] < shared_.size() && size_t(b) < shared_[now[e]].mine.size()) mine += shared_[now[e]].mine[size_t(b)];
                    const auto not_ = yet.find({now[e], b});
                    const double his = std::max(0.0, needs_[now[e]][size_t(b)] - (not_ == yet.end() ? 0 : not_->second));
                    worst = std::max(worst, his / (his + mine));
                }
                if (worst > 0.6 && !sheltered(r.id)) stop(int(1000 * std::max(0.05, (1 - worst) * 0.5)), Stop::Blockade);
                // Ships stay in port for the first days, until convoys are formed and orders are out.
            }
            for (int e = 0; e < 2; ++e) if (now[e] && s.war(now[e]) && !sheltered(r.id)) {
                int whose = -1;
                if (const double g = grip(r, now[e], s, &whose); g > 0.05) { fleets[size_t(whose)].count.stopped += int(r.ships * 2 * open / 1000 * g / 30 + 0.5); stop(int(open * (1 - g)), Stop::Blockade); }
            }
            // Convoys, when somebody who sinks ships is at war with whose trade it is.
            if (r.convoys >= 0) {
                int since = -1;
                for (uint8_t n : r.nations) if (n && s.war(n) && n < shared_.size() && shared_[n].war >= 0) since = std::max(since, shared_[n].war + r.convoys * 24);
                if (since < 0) t.convoys = -1;
                else if (t.convoys < 0) t.convoys = std::max(since, hour);
            }
            if (r.convoys >= 0) for (uint8_t n : r.nations) if (n && n < shared_.size() && s.war(n) && shared_[n].war >= 0) stop(convoyCapacity(r.kind == Route::Ocean, hour - shared_[n].war), Stop::Danger);
            // Many losses, and owners and crews stay at home for a while.
            if (t.passed > 40 && t.sunk * 100 > t.passed * 12) stop(500, Stop::Danger);
            t.passed += r.ships * open / 1000 * 2 / 30, t.open = int16_t(open), t.why = uint8_t(why);
            if (hour / 24 % 30 == 0) t.passed /= 2, t.sunk /= 2;
        }
    }
    submarines(s);
    std::vector<Merchant> near;
    // Mines on the ways: ships that sail over a field. Fields the owners know of are marked or swept round.
    for (size_t i = 0; i < mines.size(); ++i) {
        Mines& f = mines[i];
        if (f.left <= 0) continue;
        const Point middle{(f.a.x + f.b.x) / 2, (f.a.y + f.b.y) / 2};
        const double l = std::max(1.0, apart(f.a, f.b));
        near.clear(), merchants(middle, l / 2 + 4500, 1800, near);
        for (const Merchant& m : near) {
            if (s.allied(f.nation, m.flag)) continue;
            // In an hour she makes some 17 km, so that seven in ten are counted once as they pass; ships on a fairway keep to some 7 km of water, and a line covers so much of it.
            const bool known = f.known.has(m.flag);
            const double over = 0.7 * std::min(1.0, l / 7000);
            // A contact mine is struck by a hull of 16 m and what drags at it; a magnetic one on the bottom goes off some ten metres to either side as well. Ours, from the size of ships.
            const double strikes = 1 - std::pow(1 - std::min(0.5, (f.magnetic ? 36 : 20) / l), int(f.left));
            // A danger that is known is marked and gone round; what cannot be swept for months has buoys and a channel of its own after some days. The few that stray into it are ours, by the fields of autumn 1939 of which it is told what each of them sank:
            // submarines' fields of about nine mines one ship in the mean, none to four; destroyers' of 60 to 290 between two and thirteen (naval-history.net). See out/navy, which prints them.
            if (chance(m.number, 127, int(i)) > over * strikes * (!known ? 1 : !f.magnetic ? 0.02 : hour - f.found < 72 ? 0.04 : 0.004)) continue;
            f.left = int16_t(f.left - 1), ++f.sunk;
            if (f.magnetic && magnetic_ < 0) magnetic_ = hour;
            if (chance(m.number, 128, int(i)) < 0.5f) for (int n = 1; n < here_; ++n) if (!s.enemies(uint8_t(n), m.flag)) f.known.add(n), f.found = f.found < 0 ? hour : f.found;             // then they know, or think of a torpedo
            sink(m, f.nation, Cause::Mine, int(chance(m.number, 129, int(i)) * 3500), "");
        }
    }
    prowl(s);
    if (std::any_of(fleets.begin(), fleets.end(), [](const Fleet& f) { return f.order.what == Charge::Raid || f.order.what == Charge::Blockade; })) cruise(s);
    voyaging(s);
}
}
