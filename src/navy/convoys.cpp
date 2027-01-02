// Merchant ships. Nobody keeps a list of them: how many sail on a route is known, and where the how manieth of them is at any second
// follows from that. What the war does to them is kept: routes that stop, and those that were sunk.
#include <strategikon/time.hpp>
#include "map/weather.hpp"
#include "navy/navy.hpp"
#include <bit>
#include <cmath>
#include <map>

namespace navy {
namespace {
constexpr double kMile = 1852, kMonth = 730;                    // hours
uint32_t mix(uint32_t a, uint32_t b) { uint32_t h = a * 0x9e3779b1u ^ (b + 0x7f4a7c15u) * 0x85ebca77u; h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 12, h *= 0x297a2d39u; return h ^ h >> 15; }
float part(uint32_t h) { return float(h >> 8) / 16777216.0f; }
}  // namespace

const char* words(Stop s) {
    static const char* w[] = {"open", "closed by ice", "the two countries are at war", "stopped by the blockade", "a harbour is lost", "too dangerous"};
    return w[std::min(int(s), int(Stop::kStops) - 1)];
}

// Convoys. Every so many departures of a route leave in one hour instead, in columns, as soon as convoys are ordered: those already on
// their way finish it alone.
double Navy::sails(const Convoy& c) const {
    if (c.route == kTroops) { for (auto& v : voyages) if (v.id == c.number) return v.sails; return 1e9; }
    const Route& r = book->routes[size_t(c.route)];
    return (double(c.number) + part(mix(uint32_t(c.route) * 2 + c.back, 77))) * r.many() * kMonth / std::max(1, r.ships);
}
Pose Navy::station(const Convoy& c, double way, double port) const {
    const Route& r = line(c);
    if (r.way.size() < 2) return {};
    const double at = c.back ? r.length - way : way;
    size_t i = size_t(std::upper_bound(r.along.begin(), r.along.end(), at) - r.along.begin());
    i = std::clamp<size_t>(i, 1, r.way.size() - 1);
    const double from = r.along[i - 1], l = std::max(1.0, r.along[i] - from), k = at - from;
    // The whole convoy has one way of its own beside the lane.
    const double own = 2 * part(mix(uint32_t(c.number) * 2 + c.back, 78 + uint32_t(c.route))) - 1;
    auto angle = [&](size_t j) { const auto a = r.beside(j - 1, own), b = r.beside(j, own); return std::atan2(b.second - a.second, b.first - a.first); };
    auto wide = [&](size_t j) { return book->water.open(r.way[j - 1]) && book->water.open(r.way[j]) ? 1.0 : 0.25; };
    auto ease = [](double t) { t = std::clamp(t, 0.0, 1.0); return t * t * (3 - 2 * t); };
    // Bends are taken within two kilometres before and behind them, and columns close up before narrow water within five.
    double a = angle(i), w = wide(i);
    const double bend = std::min(2000.0, l / 2), close = std::min(5000.0, l / 2);
    auto blend = [&](size_t o, double off, double span, double& v, double other, bool turn) { (void)o; if (off < span) { double d = other - v; if (turn) d = std::remainder(d, 6.283185307179586); v += d * 0.5 * (1 - ease(off / span)); } };
    const double a0 = a, w0 = w;
    if (i > 1) { double v = a0; blend(i, k, bend, v, angle(i - 1), true), a = v; v = w0, blend(i, k, close, v, wide(i - 1), false), w = v; }
    if (i + 1 < r.way.size() && l - k < std::max(bend, close)) { double v = a; if (l - k < bend) v = a0, blend(i, l - k, bend, v, angle(i + 1), true), a = v; if (l - k < close) v = w0, blend(i, l - k, close, v, wide(i + 1), false), w = v; }
    const auto p = r.beside(i - 1, own), q = r.beside(i, own);
    const double t = k / l, side = (c.back ? -port : port) * w;
    Pose o;
    o.x = p.first + (q.first - p.first) * t - std::sin(a) * side, o.y = p.second + (q.second - p.second) * t + std::cos(a) * side;
    o.heading = float(c.back ? std::remainder(a + 3.141592653589793, 6.283185307179586) : a), o.speed = float(pace(c));
    return o;
}
bool Navy::guarded(const Convoy& c, double hours) const {
    const Route& r = line(c);
    if (r.way.size() < 2) return false;
    const double way = made(c, hours), off = r.home != c.back ? r.length - way : way;       // from the end where the escorts lie
    if (way <= -3000 || way >= r.length - 3000) return false;
    if (off < r.escorted) return true;
    // Farther out only where a fleet has been told to guard them.
    for (auto& f : fleets) if (f.order.what == Charge::Convoys && f.order.where && !r.way.empty()) { const Pose p = station(c, std::clamp(way, 0.0, r.length), 0); if (f.order.where.has({int32_t(p.x), int32_t(p.y)})) for (uint8_t n : r.nations) if (n && (n == f.nation || friends_[f.nation].has(n))) return true; }
    return false;
}

// `number` counts the departures of a route from the calendar's first hour; hours: now, from there. route -1 when she is not under way.
Merchant Navy::merchant(int route, int64_t number, bool back, double hours) const {
    const Route& r = book->routes[size_t(route)];
    Merchant m;
    const uint32_t h = mix(uint32_t(route) * 2 + back, uint32_t(number));
    const double every = kMonth / std::max(1, r.ships), left = (double(number) + 0.8 * part(h)) * every;
    m.speed = float(r.knots * (0.85 + 0.3 * part(mix(h, 1))) * kMile / 3600);
    if (const int32_t since = traffic[size_t(route)].convoys; since >= 0) {
        const int many = r.many(), rows = (many + r.columns - 1) / r.columns;
        const Convoy c{route, number / many, back};
        if (number >= 0 && sails(c) >= since) {
            const int place = int(number % many), column = place % r.columns, row = place / r.columns;
            const double way = made(c, hours) - row * kAstern;
            (void)rows;
            if (way < 0 || way > r.length) return m;
            const Pose p = station(c, way, (column - (r.columns - 1) * 0.5) * kColumns);
            m.x = p.x, m.y = p.y, m.heading = p.heading, m.speed = p.speed, m.convoy = int32_t(c.number);
            // Outward bound they part where the escorts turn back, each to a way of her own.
            if (r.leaves > 0 && r.home == back && way > r.leaves) {
                const double at = back ? r.length - way : way;
                size_t i = std::clamp<size_t>(size_t(std::upper_bound(r.along.begin(), r.along.end(), at) - r.along.begin()), 1, r.way.size() - 1);
                const double k = (at - r.along[i - 1]) / std::max(1.0, r.along[i] - r.along[i - 1]), own = 2 * part(mix(h, 2)) - 1, apart_ = std::clamp((way - r.leaves) / 200000, 0.0, 1.0), e = apart_ * apart_ * (3 - 2 * apart_);
                const auto a = r.beside(i - 1, own), b = r.beside(i, own);
                m.x += (a.first + (b.first - a.first) * k - m.x) * e, m.y += (a.second + (b.second - a.second) * k - m.y) * e, m.convoy = -1;
            }
            m.route = route, m.number = int(number), m.back = back;
            m.tons = int32_t(r.tons * (0.5 + 1.1 * part(mix(h, 3)))), m.flag = r.flags[mix(h, 4) % r.flags.size()], m.look = r.looks[mix(h, 5) % 3];
            return m;
        }
    }
    const double way = (hours - left) * 3600 * m.speed;
    if (way < 0 || way > r.length) return m;
    const double at = back ? r.length - way : way;
    size_t i = size_t(std::upper_bound(r.along.begin(), r.along.end(), at) - r.along.begin());
    i = std::clamp<size_t>(i, 1, r.way.size() - 1);
    const double k = std::clamp((at - r.along[i - 1]) / std::max(1.0, r.along[i] - r.along[i - 1]), 0.0, 1.0), own = 2 * part(mix(h, 2)) - 1;
    const auto a = r.beside(i - 1, own), b = r.beside(i, own);
    const double dx = b.first - a.first, dy = b.second - a.second;
    m.x = a.first + dx * k, m.y = a.second + dy * k;
    m.heading = std::atan2(float(back ? -dy : dy), float(back ? -dx : dx));
    m.route = route, m.number = int(number), m.back = back;
    m.tons = int32_t(r.tons * (0.5 + 1.1 * part(mix(h, 3)))), m.flag = r.flags[mix(h, 4) % r.flags.size()], m.look = r.looks[mix(h, 5) % 3];
    return m;
}

void Navy::merchants(Point p, double reach, double second, std::vector<Merchant>& out) const {
    const double hours = hour + second / 3600;
    for (int k = 0; k < int(book->routes.size()); ++k) {
        const Route& r = book->routes[size_t(k)];
        if (r.ships <= 0 || !traffic[size_t(k)].open || p.x + reach < r.lo.x || p.y + reach < r.lo.y || p.x - reach > r.hi.x || p.y - reach > r.hi.y) continue;
        // The part of the way that lies near: only who left at the right time can be on it.
        double from = 1e18, to = -1;
        for (size_t i = 0; i + 1 < r.way.size(); ++i) {
            const double dx = double(r.way[i + 1].x) - r.way[i].x, dy = double(r.way[i + 1].y) - r.way[i].y, l = dx * dx + dy * dy, t = l > 0 ? std::clamp(((double(p.x) - r.way[i].x) * dx + (double(p.y) - r.way[i].y) * dy) / l, 0.0, 1.0) : 0;
            const double off = std::hypot(p.x - r.way[i].x - dx * t, p.y - r.way[i].y - dy * t);
            const double wide = reach + 4000 + std::max({r.room[i].left, r.room[i].right, r.room[i + 1].left, r.room[i + 1].right});
            if (off >= wide) continue;
            const double at = r.along[i] + t * (r.along[i + 1] - r.along[i]), half = std::sqrt(wide * wide - off * off);
            from = std::min(from, std::max(r.along[i], at - half)), to = std::max(to, std::min(r.along[i + 1], at + half));
        }
        if (to < 0) continue;
        const double every = kMonth / r.ships, slow = r.knots * 0.85 * kMile, fast = r.knots * 1.15 * kMile;
        for (bool back : {false, true}) {
            const double a = back ? r.length - to : from, b = back ? r.length - from : to;       // metres since she sailed
            const int more = traffic[size_t(k)].convoys >= 0 ? r.many() : 0;       // who waits for a convoy, or sails before her own time
            for (int64_t n = int64_t((hours - b / slow) / every) - 1 - more; n <= int64_t((hours - a / fast) / every) + 1 + more; ++n) {
                // Of a route that has been cut only so many of a thousand sail.
                if (int(mix(uint32_t(k) * 977 + back, uint32_t(n)) % 1000) >= traffic[size_t(k)].open) continue;
                const Merchant m = merchant(k, n, back, hours);
                if (m.route < 0 || std::hypot(m.x - p.x, m.y - p.y) > reach) continue;
                bool lost = false;
                for (auto& g : gone) lost |= g.route == k && g.number == m.number && g.back == back;
                if (!lost) out.push_back(m);
            }
        }
    }
    for (auto& v : voyages) if (v.leg != Voyage::Gathering) for (int i = 0; i < v.ships; ++i) if (!(v.sunk >> i & 1)) if (const Merchant m = steamer(v, i, hours); std::hypot(m.x - p.x, m.y - p.y) <= reach) out.push_back(m);
}

bool Navy::does(uint8_t nation, Conduct c) const {
    const int days = book->conduct[nation][size_t(c)];
    return days >= 0 && nation < shared_.size() && shared_[nation].war >= 0 && hour - shared_[nation].war >= days * 24;
}
Point Navy::fairway(int port, int who) const {
    const Port& e = book->ports[size_t(port)];
    const Point mouth = e.lane.empty() ? e.at : e.lane.front();
    // Every stretch of a route within 45 km counts by the ships on it.
    struct Part { Point a, b; double most; };
    std::vector<Part> parts;
    double all = 0;
    for (size_t k = 0; k < book->routes.size(); ++k) {
        const Route& r = book->routes[k];
        if (!traffic[k].open || r.ships <= 0 || mouth.x + 45000 < r.lo.x || mouth.y + 45000 < r.lo.y || mouth.x - 45000 > r.hi.x || mouth.y - 45000 > r.hi.y) continue;
        for (size_t i = 0; i + 1 < r.way.size(); ++i) {
            const Point m{(r.way[i].x + r.way[i + 1].x) / 2, (r.way[i].y + r.way[i + 1].y) / 2};
            if (apart(m, mouth) > 45000 || !book->water.open(m)) continue;
            parts.push_back({r.way[i], r.way[i + 1], all += r.ships * std::sqrt(apart(r.way[i], r.way[i + 1]))});
        }
    }
    if (parts.empty()) return {};
    const double x = lot(who, 133, hour / 72) * all;
    for (auto& p : parts) if (p.most >= x) { const double k = lot(who, 134, hour / 72); return {int32_t(p.a.x + (double(p.b.x) - p.a.x) * k), int32_t(p.a.y + (double(p.b.y) - p.a.y) * k)}; }
    return {};
}

Point Navy::hunting(const Shore& s, uint8_t nation, Point from) const {
    Point best{};
    double far = 250000;
    for (size_t k = 0; k < book->routes.size(); ++k) {
        const Route& r = book->routes[k];
        bool his = false;
        for (uint8_t n : r.nations) his |= n && s.enemies(nation, n);
        if (!his || !traffic[k].open || r.ships < 40 || from.x + far < r.lo.x || from.y + far < r.lo.y || from.x - far > r.hi.x || from.y - far > r.hi.y) continue;
        for (size_t i = 0; i + 1 < r.way.size(); ++i) {
            const double dx = double(r.way[i + 1].x) - r.way[i].x, dy = double(r.way[i + 1].y) - r.way[i].y, l = dx * dx + dy * dy, t = l > 0 ? std::clamp(((double(from.x) - r.way[i].x) * dx + (double(from.y) - r.way[i].y) * dy) / l, 0.0, 1.0) : 0;
            const Point p{int32_t(r.way[i].x + dx * t), int32_t(r.way[i].y + dy * t)};
            if (const double d = apart(p, from); d < far && book->water.open(p)) far = d, best = p;
        }
    }
    return best;
}

int Navy::flow(const std::string& id) const {
    if (book) for (size_t k = 0; k < book->routes.size() && k < traffic.size(); ++k) if (book->routes[k].id == id) {
        auto share = [&](size_t i) { const Traffic& t = traffic[i]; const int sails = t.why == uint8_t(Stop::Ice) ? 1000 : t.open; return t.passed > 0 ? int64_t(sails) * std::max(0, t.passed - t.sunk) / t.passed : int64_t(sails); };
        int64_t all = share(k) * book->routes[k].ships, ships_ = book->routes[k].ships;
        for (size_t i = k + 1; i < book->routes.size(); ++i) if (book->routes[i].id == id + "~") all += share(i) * book->routes[i].ships, ships_ += book->routes[i].ships;       // who sails there alone
        return ships_ > 0 ? int(all / ships_) : int(share(k));
    }
    return -1;
}

Navy::Missing Navy::missing(const std::string& id) const {
    int64_t waits = 0, stopped = 0, sunk = 0, ships_ = 0;
    if (book) for (size_t k = 0; k < book->routes.size() && k < traffic.size(); ++k) if (book->routes[k].id == id || book->routes[k].id == id + "~") {
        const Traffic& t = traffic[k];
        const int64_t many = book->routes[k].ships, sails = t.why == uint8_t(Stop::Ice) ? 1000 : t.open;
        ships_ += many, (t.why == uint8_t(Stop::Danger) ? waits : stopped) += (1000 - sails) * many;
        if (t.passed > 0) sunk += sails * std::min(t.sunk, t.passed) / t.passed * many;
    }
    return ships_ ? Missing{int(waits / ships_), int(stopped / ships_), int(sunk / ships_)} : Missing{};
}

bool Navy::prey(const Shore& s, uint8_t hunter, const Merchant& m) const {
    if (s.enemies(hunter, m.flag)) return true;
    if (m.route >= int(book->routes.size())) return false;
    // A neutral bound for the enemy counts as his from the first weeks on, more and more; one that has nothing to do with him is let go.
    const Route& r = book->routes[size_t(m.route)];
    bool enemy = false;
    // It is whoever holds the harbour now that has the cargo; beyond the map, whose trade it is.
    for (int e = 0; e < 2; ++e) { const uint8_t n = r.ends[e] >= 0 ? holder(s, book->ports[size_t(r.ends[e])]) : r.nations[e]; enemy |= n && s.enemies(hunter, n); }
    return enemy && !s.allied(hunter, m.flag) && chance(m.number, 120, m.route) < 0.6f;
}

std::vector<Navy::Sailing> Navy::convoys() const {
    std::vector<Sailing> out;
    for (int k = 0; k < int(book->routes.size()) && k < int(traffic.size()); ++k) {
        const Route& r = book->routes[size_t(k)];
        const int32_t since = traffic[size_t(k)].convoys;
        if (since < 0 || !traffic[size_t(k)].open || r.ships <= 0) continue;
        const double every = r.many() * kMonth / r.ships, whole = r.length / pace({k, 0, false}) / 3600;
        for (bool back : {false, true}) for (int64_t n = int64_t((hour - whole) / every) - 2; n <= int64_t(hour / every) + 1; ++n) {
            const Convoy c{k, n, back};
            const double way = made(c, hour);
            if (n < 0 || sails(c) < since || way < 0 || way > r.length || (r.leaves > 0 && r.home == back && way > r.leaves)) continue;
            Sailing v;
            v.name = r.names[back] + " to " + r.names[!back], v.at = station(c, way, 0), v.code = code(c), v.nations[0] = r.nations[0], v.nations[1] = r.nations[1];
            for (int i = 0; i < r.many(); ++i) v.ships += int(mix(uint32_t(k) * 977 + back, uint32_t(n * r.many() + i)) % 1000) < traffic[size_t(k)].open;
            for (auto& g : gone) v.ships -= g.route == k && g.back == back && g.number / r.many() == n;
            for (auto& q : squadrons) if (q.sea() && q.task.order == Order::Escort && q.task.squadron == v.code) v.escorts += fit(q);
            if (v.ships > 0) out.push_back(std::move(v));
        }
    }
    for (auto& y : voyages) if (y.leg == Voyage::Sailing) {
        const Convoy c{kTroops, y.id, false};
        Sailing v;
        v.name = y.what.name, v.at = station(c, std::clamp(made(c, hour), 0.0, y.line.length), 0), v.code = code(c), v.nations[0] = y.what.nation, v.ships = y.ships - std::popcount(y.sunk);
        for (auto& q : squadrons) if (q.sea() && q.task.order == Order::Escort && q.task.squadron == v.code) v.escorts += fit(q);
        out.push_back(std::move(v));
    }
    return out;
}
bool Navy::ours(const Shore& s, uint8_t nation, const Convoy& c) const {
    if (c.route == kTroops) { for (auto& v : voyages) if (v.id == c.number) return s.allied(nation, v.what.nation); return false; }
    if (c.route < 0 || c.route >= int(book->routes.size())) return false;
    for (uint8_t o : book->routes[size_t(c.route)].nations) if (o && s.allied(nation, o)) return true;
    return false;
}
int32_t Navy::convoyNear(Point at, double reach, Nations friends, std::string* name) const {
    std::vector<Merchant> near;
    merchants(at, reach, 0, near);
    const Merchant* best = nullptr;
    auto known_ = [&](const Merchant& m) {                      // only his own side's: where the enemy's are nobody has told him
        if (m.route == kTroops) { for (auto& v : voyages) if (v.id == m.convoy) return bool(friends.has(v.what.nation)); return false; }
        const auto& n = book->routes[size_t(m.route)].nations;
        return (n[0] && friends.has(n[0])) || (n[1] && friends.has(n[1]));
    };
    for (auto& m : near) if (m.convoy >= 0 && known_(m) && (!best || std::hypot(m.x - at.x, m.y - at.y) < std::hypot(best->x - at.x, best->y - at.y))) best = &m;
    if (!best) return 0;
    if (best->route == kTroops) { if (name) for (auto& v : voyages) if (v.id == best->convoy) *name = "the troopships of " + v.what.name; return code({kTroops, best->convoy, false}); }
    if (name) *name = "the convoy from " + book->routes[size_t(best->route)].names[best->back] + " to " + book->routes[size_t(best->route)].names[!best->back];
    return code({best->route, best->convoy, best->back});
}
std::string Navy::convoyed(const Squadron& q) const {
    if (q.task.order != Order::Escort || q.task.squadron >= -1) return "";
    const Convoy c = convoy(q.task.squadron);
    if (c.route == kTroops) { for (auto& v : voyages) if (v.id == c.number) return "the troopships of " + v.what.name; return ""; }
    const Route& r = book->routes[size_t(c.route)];
    return "a convoy from " + r.names[c.back] + " to " + r.names[!c.back];
}

double Navy::overland(const Shore& s, uint8_t nation, Point a, Point b) const {
    const int n = int(apart(a, b) / 40000);
    double d = 0;
    for (int i = 1; i < n; ++i) {
        const Point p{int32_t(a.x + (double(b.x) - a.x) * i / n), int32_t(a.y + (double(b.y) - a.y) * i / n)};
        if (!book->water.sea(book->water.at(p))) if (const uint8_t o = s.owner(p); o && !s.lets(nation, o)) d += 40000;
    }
    return d;
}

double Navy::farther(int port, Point p, uint64_t shut) const {
    const int w = book->water.nearest({int32_t(std::lround(p.x / 40000.0) * 40000), int32_t(std::lround(p.y / 40000.0) * 40000)}, 12);
    if (w < 0) return 1e9;
    const auto [i, fresh] = far_.try_emplace({port, w, shut}, 1e9);
    if (!fresh) return i->second;
    const Port& e = book->ports[size_t(port)];
    Water::Ship a;
    a.shut = shut;
    const auto way = book->water.way(e.lane.empty() ? e.at : e.lane.front(), book->water.middle(w), a);
    if (way.size() < 2) return i->second;
    double d = 0;
    for (size_t k = 0; k + 1 < way.size(); ++k) d += apart(way[k], way[k + 1]);
    return i->second = d;
}

// Who can hold off what waits for troops at the end of their way: whoever is at war with the enemy whose ships are at home nearest to it. Britain's men off Palermo had French battleships beside them, France was at peace
// with Italy, and motor torpedo boats sank all thirty steamers under their guns.
uint8_t Navy::waiting(const Shore& s, const Voyage& v) const {
    const Point end = v.to >= 0 ? book->ports[size_t(v.to)].at : v.what.to;
    double least = 1e18;
    uint8_t who = 0;
    for (auto& q : squadrons) if (!q.ships.empty() && q.station < 0 && q.home >= 0 && s.enemies(v.what.nation, q.nation)) if (const double d = apart(book->ports[size_t(q.home)].at, end); d < least) least = d, who = q.nation;
    return who;
}
void Navy::escorts(const Shore& s) {
    std::map<int32_t, uint8_t> foe;                             // [voyage]: waiting()
    for (auto& v : voyages) if (v.leg <= Voyage::Sailing) foe[v.id] = waiting(s, v);
    auto fights = [&](uint8_t nation, int32_t voyage) { const auto f = foe.find(voyage); return f == foe.end() || !f->second || s.enemies(nation, f->second); };
    // Finds one more squadron for a convoy that needs it: ours, idle, sound, the nearest; sloops and old destroyers before the fleet's. only: of that fleet, whose order it is.
    auto send = [&](const Convoy& c, const uint8_t (&nations)[2], int most, double near, int only = -1) {
        int has = 0;
        for (auto& q : squadrons) has += q.task.order == Order::Escort && q.task.squadron == code(c) && q.kind > Kind::Cruiser;        // a great ship beside them, lend(), is no eye for submarines
        if (has >= most) return;
        const Route& r = line(c);
        const Pose m = station(c, std::clamp(made(c, hour + 8), 0.0, r.length), 0);
        const Point meet{int32_t(m.x), int32_t(m.y)};
        int best = -1;
        double far = only >= 0 ? 1100000 : has ? near : 480000;
        std::vector<std::pair<double, int>> some;               // by the straight line
        for (int j = 0; j < int(squadrons.size()); ++j) {
            const Squadron& q = squadrons[size_t(j)];
            if (q.held || q.port < 0 || q.task.order != Order::Stay || q.nextIn >= 0 || hour < q.rest || !(q.kind == Kind::Escort || q.kind == Kind::Destroyer || q.kind == Kind::TorpedoBoat) || !fit(q) || knots(q, true) < 14) continue;
            if (only >= 0 ? q.fleet != only : charged(q) && charged(q)->order.what != Charge::Convoys && !(charged(q)->order.what == Charge::Landing && c.route == kTroops)) continue;       // it has something else to do
            bool ours = false;
            const bool own = only < 0 && idle(s, q);            // without an order for it: with the ships of his own country
            for (uint8_t o : nations) ours |= o && s.war(q.nation) && (own ? q.nation == o : s.allied(q.nation, o));
            if (!ours || miles(q) < 900 || (c.route == kTroops && !fights(q.nation, int32_t(c.number)))) continue;
            bool sound = true;
            for (int i : q.ships) sound &= !ships[size_t(i)].fit() || (ships[size_t(i)].hull > 800 && ships[size_t(i)].engine > 750);
            if (const double d = apart(book->ports[size_t(q.port)].at, meet) + (q.kind == Kind::Escort ? 0 : knots(q, true) > 35 ? 180000 : 60000); sound && d < far) some.push_back({d, j});
        }
        std::sort(some.begin(), some.end());
        for (auto& [d, j] : some) if (d < far) {                // a straight line from Glasgow to the Forth is short, the way by sea leads round Scotland
            const Squadron& q = squadrons[size_t(j)];
            const double extra = d - apart(book->ports[size_t(q.port)].at, meet), way = extra + farther(q.port, meet, shut(s, q.nation));
            if (way < far) far = way, best = j;
        }
        if (best < 0) return;
        Squadron& q = squadrons[size_t(best)];
        q.task = {}, q.task.order = Order::Escort, q.task.squadron = code(c), q.why = int16_t(Why::Trade), q.task.from = has;
    };
    // First those whose fleet has been told to: every convoy that comes through its stretch of sea, with more of them the more that sea is worth to him.
    for (size_t i = 0; i < fleets.size(); ++i) if (const Fleet& f = fleets[i]; (f.order.what == Charge::Convoys || f.order.what == Charge::Landing) && s.war(f.nation)) {
        const int most = f.order.risk == Risk::Careful ? 2 : f.order.risk == Risk::Usual ? 3 : 4;
        for (auto& v : voyages) if (v.leg == Voyage::Sailing || (v.leg == Voyage::Loading && v.sails - hour <= 12)) if (f.order.where.has(v.what.to, 40000) || (v.to >= 0 && f.order.where.has(book->ports[size_t(v.to)].at, 40000))) { const uint8_t n[2] = {v.what.nation, 0}; send({kTroops, v.id, false}, n, most + 1, 0, int(i)); }
        if (f.order.what == Charge::Convoys) for (int k = 0; k < int(book->routes.size()); ++k) {
            const Route& r = book->routes[size_t(k)];
            const int32_t since = traffic[size_t(k)].convoys;
            if (since < 0 || !traffic[size_t(k)].open || !ours(s, f.nation, {k, 0, false})) continue;
            const double every = r.many() * kMonth / std::max(1, r.ships), whole = r.length / pace({k, 0, false}) / 3600;
            for (bool back : {false, true}) for (int64_t n = int64_t((hour - whole) / every) - 1; n <= int64_t((hour + 12) / every) + 1; ++n) {
                const Convoy c{k, n, back};
                if (n < 0 || sails(c) < since || !guarded(c, hour + 10)) continue;
                const Pose p = station(c, std::clamp(made(c, hour + 10), 0.0, r.length), 0);
                if (f.order.where.has({int32_t(p.x), int32_t(p.y)}, 60000) && (!guarded(c, hour) || made(c, hour) < 60000 || hour % 12 == int(i) % 12)) send(c, r.nations, most, 0, int(i));
            }
        }
    }
    // And the great ships of a fleet that covers a landing go with the transports, shared out among all of them by their strength, from two days before: from Scapa Flow to the Thames it is a day and a half.
    for (size_t i = 0; i < fleets.size(); ++i) if (const Fleet& f = fleets[i]; f.order.what == Charge::Landing && s.war(f.nation)) {
        struct With { double has; const Voyage* v; };
        std::vector<With> with;
        double all = 0;
        auto great = [&](const Squadron& q) { return q.fleet == int(i) && q.kind <= Kind::Cruiser && !q.ships.empty() && q.station < 0; };
        for (auto& v : voyages) if (s.allied(f.nation, v.what.nation) && fights(f.nation, v.id) && v.leg <= Voyage::Sailing && !v.home && (f.order.where.has(v.what.to, 40000) || (v.to >= 0 && f.order.where.has(book->ports[size_t(v.to)].at, 40000)))) {
            double has = 0;
            for (auto& q : squadrons) if (great(q) && q.task.order == Order::Escort && q.task.squadron == code({kTroops, v.id, false})) has += strength(q);
            with.push_back({has, &v}), all += has;
        }
        if (with.empty()) continue;
        std::vector<int> idle_;
        for (int k = 0; k < int(squadrons.size()); ++k) if (const Squadron& q = squadrons[size_t(k)]; great(q) && !q.held && q.port >= 0 && q.task.order == Order::Stay && q.nextIn < 0 && hour >= q.rest && fit(q) && knots(q, true) >= 14 && miles(q) > 900) {
            bool sound = true;
            for (int n : q.ships) sound &= !ships[size_t(n)].fit() || (ships[size_t(n)].hull > 750 && ships[size_t(n)].engine > 700);
            if (sound) idle_.push_back(k), all += strength(q);
        }
        std::stable_sort(idle_.begin(), idle_.end(), [&](int a, int b) { return strength(squadrons[size_t(a)]) > strength(squadrons[size_t(b)]); });
        for (int k : idle_) {
            Squadron& q = squadrons[size_t(k)];
            // The one that has least, of those it can still come up with: a battleship at Scapa Flow was counted for a convoy that was past Gibraltar, so that it had nobody.
            With* least = nullptr;
            for (auto& w : with) {
                const Pose m = station({kTroops, w.v->id, false}, std::clamp(made({kTroops, w.v->id, false}, hour + 24), 0.0, w.v->line.length), 0);
                if (apart(book->ports[size_t(q.port)].at, {int32_t(m.x), int32_t(m.y)}) <= 1600000 && (!least || w.has < least->has)) least = &w;
            }
            if (!least) continue;
            least->has += strength(q);                          // it is meant for these, and waits if they do not sail yet
            const Voyage& v = *least->v;
            if (v.leg != Voyage::Sailing && !(v.leg == Voyage::Loading && v.sails - hour <= 48)) continue;
            const Convoy c{kTroops, v.id, false};
            q.task = {}, q.task.order = Order::Escort, q.task.squadron = code(c), q.why = int16_t(Why::Land), q.task.from = 1;
        }
    }
    // Troops before all else; then the convoys proper; colliers and the like have what is left.
    for (auto& v : voyages) if (v.leg == Voyage::Sailing || (v.leg == Voyage::Loading && v.sails - hour <= 12)) { const uint8_t n[2] = {v.what.nation, 0}; send({kTroops, v.id, false}, n, 2, 400000); }
    for (int turn = 0; turn < 2 * int(book->routes.size()); ++turn) {
        const int k = turn % int(book->routes.size());
        const Route& r = book->routes[size_t(k)];
        if ((r.kind == Route::Convoy || r.kind == Route::Ocean) != (turn < int(book->routes.size()))) continue;
        const int32_t since = traffic[size_t(k)].convoys;
        if (since < 0 || !traffic[size_t(k)].open) continue;
        const double every = r.many() * kMonth / std::max(1, r.ships), whole = r.length / pace({k, 0, false}) / 3600;
        for (bool back : {false, true}) for (int64_t n = int64_t((hour - whole) / every) - 1; n <= int64_t((hour + 12) / every) + 1; ++n) {
            const Convoy c{k, n, back};
            if (n < 0 || sails(c) < since) continue;
            // They are sent when it is about to leave, or will soon be where they go out to meet it.
            if (guarded(c, hour + 10) && (!guarded(c, hour) || made(c, hour) < 60000)) send(c, r.nations, 2, 120000);
        }
    }
    if (s.still && s.war(s.still)) lend(s);
}
// Of Shore::still: his great ships lie in harbour without an order, but for one case: an enemy cruiser or battleship is reported near a convoy of his own, or his troops at sea. Then the nearest that is a match for it goes out to that
// convoy and with it, as the old battleships did in the winter of 1939; not after the raider, and not more than three of them at a time.
void Navy::lend(const Shore& s) {
    constexpr double kNear = 500000, kOut = 900000;             // how near a raider is a danger to a convoy, and from how far help comes [ours]
    const uint8_t me = s.still;
    struct Raider { Point at; double strong; };
    std::vector<Raider> all;
    const auto& files = known[me];
    static constexpr double kLooks[] = {900, 250, 160};         // battleship, carrier, cruiser: as in Navy::think()
    for (size_t k = 0; k < files.size() && k < squadrons.size(); ++k) if (const Sight& x = files[k]; x.hour >= 0 && hour - x.hour <= 48 && !(x.flags & (Sight::Port | Sight::Peace)) && x.kind <= uint8_t(Kind::Cruiser) && s.enemies(me, squadrons[k].nation)) all.push_back({x.at, kLooks[x.kind] * std::max<int>(1, x.ships)});
    if (all.empty()) return;
    auto great = [](const Squadron& q) { return q.kind == Kind::Battleship || q.kind == Kind::Cruiser; };
    int out = 0;
    for (auto& q : squadrons) out += q.nation == me && great(q) && idle(s, q) && q.task.order == Order::Escort && q.task.squadron < -1;
    auto help = [&](const Convoy& c) {
        const Pose m = station(c, std::clamp(made(c, hour + 8), 0.0, line(c).length), 0);
        const Point meet{int32_t(m.x), int32_t(m.y)};
        double foe = 0;
        for (auto& r : all) if (apart(r.at, meet) < kNear) foe = std::max(foe, r.strong);
        if (foe <= 0 || out >= 3) return;
        for (auto& q : squadrons) if (great(q) && q.task.order == Order::Escort && q.task.squadron == code(c)) return;      // somebody is with it
        int best = -1;
        double far = kOut;
        for (size_t j = 0; j < squadrons.size(); ++j) if (const Squadron& q = squadrons[j]; q.nation == me && great(q) && idle(s, q) && !charged(q) && !q.ships.empty() && q.station < 0 && q.port >= 0 && q.task.order == Order::Stay && q.nextIn < 0 && hour >= q.rest && fit(q) && knots(q, true) >= 14 && miles(q) > 1500 && strength(q) >= 0.8 * foe) {
            bool sound = true;
            for (int i : q.ships) sound &= !ships[size_t(i)].fit() || (ships[size_t(i)].hull > 800 && ships[size_t(i)].engine > 750);
            if (!sound || apart(book->ports[size_t(q.port)].at, meet) > far) continue;
            if (const double way = apart(book->ports[size_t(q.port)].at, meet) + farther(q.port, meet, shut(s, me)); way < far) far = way, best = int(j);
        }
        if (best < 0) return;
        Squadron& q = squadrons[size_t(best)];
        q.task = {}, q.task.order = Order::Escort, q.task.squadron = code(c), q.why = int16_t(Why::Enemy), q.task.from = 1, ++out;
    };
    for (auto& v : voyages) if (v.what.nation == me && (v.leg == Voyage::Sailing || (v.leg == Voyage::Loading && v.sails - hour <= 12))) help({kTroops, v.id, false});
    for (int k = 0; k < int(book->routes.size()); ++k) {
        const Route& r = book->routes[size_t(k)];
        const int32_t since = traffic[size_t(k)].convoys;
        if (since < 0 || !traffic[size_t(k)].open || (r.nations[0] != me && r.nations[1] != me)) continue;
        const double every = r.many() * kMonth / std::max(1, r.ships), whole = r.length / pace({k, 0, false}) / 3600;
        for (bool back : {false, true}) for (int64_t n = int64_t((hour - whole) / every) - 1; n <= int64_t((hour + 12) / every) + 1; ++n) {
            const Convoy c{k, n, back};
            if (n < 0 || sails(c) < since || !guarded(c, hour + 10)) continue;
            help(c);
        }
    }
}

bool Navy::shepherd(const Shore& s, int k) {
    Squadron& q = squadrons[size_t(k)];
    if (q.task.order != Order::Escort || q.task.squadron >= -1) return false;
    const Convoy c = convoy(q.task.squadron);
    const bool there = c.route == kTroops ? line(c).way.size() > 1 : c.route < int(book->routes.size()) && traffic[size_t(c.route)].convoys >= 0 && traffic[size_t(c.route)].open;
    // Who has been ordered to it by hand goes out to where its escort begins, however far that is; the staffs send somebody when it is near.
    bool soon = guarded(c, hour) || guarded(c, hour + 12);
    for (int h = 2; (q.held || q.kind <= Kind::Cruiser) && !soon && h <= 62; h += 4) soon = guarded(c, hour + h);
    if (q.sea() && c.route != kTroops && guarded(c, hour) && !guarded(c, hour + 1) && charged(q) && !q.task.from) ++fleets[size_t(q.fleet)].count.convoys;       // brought through
    if (!there || !soon || (q.sea() && guarded(c, hour) && !guarded(c, hour + 1))) {
        q.task = {}, q.why = int16_t(Why::Home);
        // Those who came with a landing do not go home when it has reached its shore: they lie off it as long as the steamers do.
        if (q.sea() && c.route == kTroops && ((charged(q) && charged(q)->order.what == Charge::Landing) || idle(s, q))) for (auto& v : voyages) if (v.id == c.number && v.what.shore && !v.home) if (const int w = book->water.nearest(v.what.to, 8); w >= 0)
            q.task.order = Order::Patrol, q.task.at = book->water.middle(w), q.task.reach = 8000, q.why = int16_t(Why::Land);
        if (q.sea()) sail(s, k);
        return false;
    }
    const Route& r = line(c);
    // The first ones go ahead of it, the others on its side towards the enemy's coast, or what is taken for it.
    const double side = q.task.from ? (r.columns * 0.5 * kColumns + 900) : 0, ahead = q.task.from ? -600 : 1500;
    auto place = [&](double hours) { return station(c, std::clamp(made(c, hours) + ahead, 0.0, r.length), side); };
    const Pose end = place(hour + 1.0);
    const double fast = knots(q, true) * 0.9 * 1852;
    if (q.sea()) {
        const Point here = along(q, q.gone);
        const Pose now = place(hour);
        const double off = std::hypot(now.x - here.x, now.y - here.y), way = std::hypot(end.x - here.x, end.y - here.y);
        bool open = true;
        for (int j = 1; j < 8; ++j) open &= book->water.open({int32_t(here.x + (end.x - here.x) * j / 8), int32_t(here.y + (end.y - here.y) * j / 8)});
        if (off < 100 || (way < fast && open)) {                // on station, or there within the hour
            // What lies before it is dropped: from here it goes as the convoy does.
            double l = 0;
            size_t i = 0;
            while (i + 1 < q.path.size() && l + apart(q.path[i], q.path[i + 1]) < q.gone) l += apart(q.path[i], q.path[i + 1]), ++i;
            q.path.resize(std::min(q.path.size(), i + 1)), q.limit.resize(q.path.size());
            if (!(q.path.back() == here)) q.path.push_back(here), q.limit.push_back(0);
            l = span(q), q.gone = int32_t(l);
            q.run.clear(), q.run.push_back({0, q.gone});
            for (int j = 1; j <= 6; ++j) {
                const Pose p = place(hour + j / 6.0);
                const double t = j / 6.0, fade = off < 100 ? 1 : t;      // closing up, the difference shrinks
                const Point to{int32_t(p.x + (here.x - now.x) * (1 - fade) * (off < 100 ? 0 : 1)), int32_t(p.y + (here.y - now.y) * (1 - fade) * (off < 100 ? 0 : 1))};
                if (apart(q.path.back(), to) > 1) l += apart(q.path.back(), to), q.path.push_back(to), q.limit.push_back(0);
                q.run.push_back({j * 600, int32_t(l)});
            }
            q.knots = int16_t(std::max(1.0, (l - q.gone) / 1852 + 0.5));
            return true;
        }
    }
    // On the way to where it will be when they can be there.
    if (q.port >= 0 || q.path.size() < 2 || q.gone + 1 >= span(q) || (hour - q.sailed) % 6 == 5) {
        const Point here = q.port >= 0 ? book->ports[size_t(q.port)].at : along(q, q.gone);
        const double cruise = knots(q, true) * 0.6 * 1852;
        double when = hour + 1.0;
        for (; when < hour + 40; when += 1) { const Pose p = place(when); if (std::hypot(p.x - here.x, p.y - here.y) * 1.25 < cruise * (when - hour)) break; }
        const Pose p = place(when);
        const int near = book->water.nearest({int32_t(p.x), int32_t(p.y)});
        if (near < 0 || !head(s, k, book->water.open({int32_t(p.x), int32_t(p.y)}) ? Point{int32_t(p.x), int32_t(p.y)} : book->water.middle(near), -1)) q.task = {}, q.why = int16_t(Why::Home);
    }
    return false;
}

// Submarines on the ways of trade, step by step: seen, headed off, fired at, hit, sunk. What each step rests on stands beside it; none of these
// numbers was chosen by looking at how many ships are lost in the end.
void Navy::submarines(const Shore& s) {
    // B.d.U.'s war log, 21 January 1940: at least 25 % of all shots were failures of the torpedo, and those were 40.9 % of the shots that brought nothing.
    // So 61 % brought nothing and 39 % struck.
    constexpr float kStrikes = 0.39f;
    // Ours, from no figure: a tramp or tanker struck once sinks in five of six cases; a gun and charges do for an unarmed ship in four of five.
    constexpr float kFatal = 0.83f, kGun = 0.8f;
    // Ours, from speeds: seventeen knots on the surface head off a ship of nine from almost anywhere in sight, if nothing forces the boat under. Near
    // the enemy's coast something mostly does: "boats stationed immediately off the coast were less successful, too much hindered by patrol" (B.d.U., 2 October 1939).
    constexpr float kOpen = 0.7f, kCoast = 0.35f, kConvoy = 0.5f;
    std::vector<Merchant> near;
    for (int k = 0; k < int(squadrons.size()); ++k) {
        const Squadron& q = squadrons[size_t(k)];
        if (q.ships.empty() || !q.sea() || !s.war(q.nation) || q.kind != Kind::Submarine || (q.task.order != Order::Raid && q.task.order != Order::Patrol)) continue;
        if (!does(q.nation, Conduct::Unseen)) continue;
        // Who rules the sea stops ships and searches them; only the weaker one sinks them from below [as the orders were in 1939].
        const Pose p = lead(k, 1800);
        const Point here{int32_t(p.x), int32_t(p.y)};
        const int sea = book->basin(here);
        if (sea >= 0 && q.nation < shared_.size() && size_t(sea) < shared_[q.nation].mine.size() && !needs_.empty() && shared_[q.nation].mine[size_t(sea)] > needs_[q.nation][size_t(sea)]) continue;
        const int boat = q.ships[0];
        const Ship& a_ = ships[size_t(boat)];
        const bool ocean = book->classes[size_t(a_.type)].torpedoes > 8;
        if (!ships[size_t(boat)].fit() || will(boat).gone()) continue;
        // In a gale nobody can stand at the tower's sights or keep a boat at periscope depth: from strength 7 on, a mean of 14 metres a second.
        double wind = 0;
        if (weather()) { const map::Sky w = weather()->at(hour + 0.5, here.x, here.y); wind = std::hypot(w.windX, w.windY); }
        if (wind > 14) continue;
        // Where the enemy's aircraft and patrols come by, a boat is under water by day: it sees what a periscope sees, and nothing on the surface can be overtaken from there.
        // "Strong air activity all around England", "too much hindered by patrol" (B.d.U., 2 October 1939). How far that reaches is ours: 300 km from a harbour that counts.
        bool coast = false;
        for (Point e : shared_[q.nation].theirs) coast |= apart(e, here) < 300000;
        // From a tower four metres above the water: smoke as far as the air is clear, by night a shadow at a few kilometres. A convoy shows farther. Ours.
        const bool night = dark(here, 1800), under = coast && !night;
        const double clear = std::min(20000, sight(here, hour)), eye = night ? 5000 : under ? std::min(8000.0, clear) : clear * 0.9, many = night ? 8000 : under ? eye : eye * 1.3;
        near.clear(), merchants(here, many + 6000, 1800, near);
        std::vector<int32_t> told;                              // convoys met already in this hour
        auto fire = [&](const Merchant& m, int salvo, int n) {  // torpedoes at one ship; true: struck
            Ship& a = will(boat);
            const int shots = std::min<int>(a.torpedoes, m.tons > 4000 ? 2 : 1);
            bool hit = false;
            for (int o = 0; o < shots; ++o) hit |= chance(k, 124, n * 64 + salvo * 8 + o) < kStrikes * craft[q.nation].strikes;
            a.torpedoes = int16_t(a.torpedoes - shots);
            return hit && chance(k, 127, n * 8 + salvo) < kFatal;
        };
        for (const Merchant& m : near) {
            if (will(boat).gone()) break;
            const int second = 200 + int(chance(k, 122, m.number) * 3200);
            if (m.convoy < 0) {
                // One chance for each ship that comes into sight.
                if (std::hypot(m.x - p.x, m.y - p.y) > eye || !prey(s, q.nation, m)) continue;
                const Merchant was = merchant(m.route, m.number, m.back, hour - 0.5);
                if (was.route >= 0 && std::hypot(was.x - p.x, was.y - p.y) <= eye) continue;
                // By prize law she must be stopped, searched and her crew seen into boats. Near the enemy's coast that is "out of the question, owing to the patrols and the
                // proximity of the enemy bases" (B.d.U., October 1939). A neutral has a right to it for longer than an enemy.
                const bool warned = !does(q.nation, Conduct::Unwarned) || !s.war(m.flag);
                if (warned && (coast || night || wind > 10)) continue;      // nor by night, nor when no lifeboat can be put out
                if (chance(k, 121, m.number + m.route * 7) > (under ? kCoast : kOpen)) continue;
                // Where a whole fleet of boats lies on the lanes by order, ships are led round the place as well, once one has been reported there: half of them get clear [ours, as with convoys].
                if (charged(q)) if (const uint8_t whose = m.flag; whose < known.size()) if (const auto& files = known[whose]; size_t(k) < files.size() && files[size_t(k)].hour >= 0 && hour - files[size_t(k)].hour < 96 && apart(files[size_t(k)].at, here) < 200000 && chance(k, 129, m.number) < 0.5f) continue;
                Ship& a = will(boat);
                const bool gun = !night && !coast && a.shells >= 100 && book->classes[size_t(a.type)].guns.number && (a.torpedoes == 0 || chance(k, 123, m.number) < 0.4f);
                if (gun) { a.shells = int16_t(a.shells - 90); if (chance(k, 124, m.number * 64) < kGun) sink(m, q.nation, Cause::Guns, second, a.name, k); }
                else if (a.torpedoes > 0 && fire(m, 0, m.number)) sink(m, q.nation, Cause::Torpedo, second, a.name, k);
                continue;
            }
            const Convoy c{m.route, m.convoy, m.back};
            if (std::find(told.begin(), told.end(), code(c)) != told.end()) continue;
            told.push_back(code(c));
            const Route& r = line(c);
            const double middle = size(c) / std::max<int>(1, r.columns) * kAstern * 0.5;
            const Pose now = station(c, std::clamp(made(c, hour + 0.5) - middle, 0.0, r.length), 0), was = station(c, std::clamp(made(c, hour - 0.5) - middle, 0.0, r.length), 0);
            if (std::hypot(now.x - p.x, now.y - p.y) > many || std::hypot(was.x - p.x, was.y - p.y) <= many || !prey(s, q.nation, m)) continue;
            int by = 0;                                         // ships that watch over it
            for (auto& e : squadrons) if (e.sea() && e.task.order == Order::Escort && e.task.squadron == code(c) && std::hypot(along(e, e.gone).x - now.x, along(e, e.gone).y - now.y) < 20000) by += fit(e);
            // Who has sunk a ship or was seen is on the Admiralty's chart, and convoys are led round the place for some days. Half of them get clear [ours].
            uint8_t whose = 0;
            for (uint8_t n : r.nations) if (n && s.enemies(q.nation, n)) whose = n;
            if (const auto& files = known[whose]; size_t(k) < files.size() && files[size_t(k)].hour >= 0 && hour - files[size_t(k)].hour < 96 && apart(files[size_t(k)].at, here) < 200000 && chance(k, 129, m.convoy) < 0.5f) continue;
            if (ocean) tell(second, here, q.nation, m.flag, 0, a_.name + " sights a convoy " + place(here), k, boat, true);
            if (chance(k, 121, m.convoy + m.route * 7) > kConvoy * (under ? kCoast / kOpen : 1) * (1 - std::min(0.6f, 0.12f * float(by) * craft[whose].guards))) continue;
            // From one place two of its ships can be fired at, seldom more, before it is past.
            int done = 0;
            for (const Merchant& o : near) if (o.route == m.route && o.convoy == m.convoy && o.back == m.back && done < 2 && will(boat).torpedoes > 0 && std::hypot(o.x - now.x, o.y - now.y) < 6000 && chance(k, 128, o.number) < 0.25f) if (fire(o, ++done, o.number)) sink(o, q.nation, Cause::Torpedo, second + done * 40, ships[size_t(boat)].name, k);
            if (done && by && chance(k, 125, m.convoy) < (0.06f + 0.03f * float(std::min(by, 5))) * craft[whose].finds) {
                Ship& a = will(boat);
                a.hull = int16_t(std::max(80, a.hull - 150 - int(chance(k, 126, m.convoy) * 700)));
                tell(std::min(3599, second + 300), here, q.nation, m.flag, 1, a.name + " is damaged by depth charges " + place(here), k, boat, true);
            }
        }
    }
}

void Navy::prowl(const Shore& s) {
    // Mines from the air: a few seaplanes in some nights, against the harbours within their reach. Some 70 mines in the last ten days of November 1939.
    for (int k = 0; k < int(flights.size()); ++k) {
        Flight& f = flights[size_t(k)];
        if (f.nation == s.still && std::none_of(fleets.begin(), fleets.end(), [&](const Fleet& o) { return o.nation == f.nation && (o.left || o.order.what == Charge::Lay); })) continue;         // nor do they lay any unasked
        if (hour % 24 != 22 || f.planes < 3 || !s.war(f.nation) || !does(f.nation, Conduct::AirMines) || s.enemies(f.nation, s.owner(f.at)) || lot(-1000 - k, 135, hour / 24) > 0.10f || sight(f.at, hour) < 5000) continue;
        int best = -1;
        double v = 0;
        for (size_t p = 0; p < book->ports.size(); ++p) if (const Port& e = book->ports[p]; !e.station && e.size >= 3 && s.enemies(f.nation, holder(s, e)) && apart(e.at, f.at) < f.reach * 1000.0) if (const double w = e.size * (0.4 + chance(-1000 - k, 136, int(p))); w > v) v = w, best = int(p);
        if (best < 0) continue;
        const Point at_ = fairway(best, -1000 - k);
        if ((!at_.x && !at_.y) || !dark(at_, 3000)) continue;
        const int n = std::max(1, f.planes / 2) * f.load;
        const double a = chance(-1000 - k, 137) * 6.2832, l = 2500;
        Nations told;
        for (int o = 1; o < here_; ++o) if (o == f.nation || s.allied(f.nation, uint8_t(o))) told.add(o);
        mines.push_back({f.nation, at_, {int32_t(at_.x + std::cos(a) * l), int32_t(at_.y + std::sin(a) * l)}, true, int16_t(n), int16_t(n), hour, told, false});
        tell(3000, at_, f.nation, holder(s, book->ports[size_t(best)]), 1, f.name + ": " + std::to_string(n) + " mines laid by aircraft " + place(at_), -1, -1, true);
        if (chance(-1000 - k, 138) < 0.15f) --f.planes;
    }
    // Bombers that look for merchant ships by day. What they find is mostly small and alone.
    std::vector<Merchant> near;
    for (const Planes& g : s.planes) {
        if (g.planes < 4 || g.torpedo || !does(g.nation, Conduct::AirTrade) || book->routes.empty() || chance(g.group, 139) > 0.35f) continue;
        const Route* on = &book->routes[std::min(book->routes.size() - 1, size_t(chance(g.group, 140) * float(book->routes.size())))];
        if (on->way.size() < 2) continue;
        Point p = on->way[std::min(on->way.size() - 1, size_t(chance(g.group, 141) * float(on->way.size())))];
        if (g.within) for (int n = 1; n < 24 && apart(p, g.about) > g.within; ++n) on = &book->routes[std::min(book->routes.size() - 1, size_t(chance(g.group, 140, n) * float(book->routes.size())))], p = on->way.empty() ? p : on->way[std::min(on->way.size() - 1, size_t(chance(g.group, 141, n) * float(on->way.size())))];
        if (g.within && apart(p, g.about) > g.within) continue;
        if (apart(p, g.at) > g.reach * 1000.0 || dark(p, 1800) || sight(p, hour) < 8000 || overland(s, g.nation, g.at, p) > kDeep) continue;
        near.clear(), merchants(p, 30000, 1800, near);
        int left = std::min<int>(g.planes, 9);
        for (const Merchant& m : near) {
            if (left < 3 || !prey(s, g.nation, m)) continue;
            left -= 3;
            const int second = 300 + int(chance(m.number, 142, m.route) * 3000);
            if (chance(m.number, 143, m.route) < 0.16 * g.quality / 100.0 * std::min(1.0, 2500.0 / m.tons)) sink(m, g.nation, Cause::Bombs, second, "aircraft");
        }
    }
}

} // namespace navy
