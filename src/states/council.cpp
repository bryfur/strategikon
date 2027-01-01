// What a government that nobody leads decides by itself beside the crises: the questions of its quarter, which until now only a player was asked, and its long aim (paths.cpp).
// History's answer changes nothing, so a world in which everybody gives it is the one the tables were fitted to (Council::History). With Council::Temper each government answers by what it is like in
// this world: the same throw that makes it firm or soft in a crisis makes it choose the harder or the softer course here. What a course is, is read off what it does and nothing else.
// Somebody outside can answer in its place (`guided`, src/mind): resolve(), sets(), advise(). He is waited for some days; then it decides as if he were not there.
#include "states.hpp"
#include <algorithm>

namespace states {
namespace {
// All ours.
constexpr int kHistory = 120;                                   // tenths of points that history's answer has before the others: with two others, both as good, it is given in six of ten worlds
constexpr int kTemper = 14;                                     // tenths of points for each point of edge, of a government as firm as two worlds of three have none firmer or softer
constexpr int kSits = 60;                                       // days from the first of the quarter within which its council sits over the question
constexpr int kWaits = 6;                                       // days for whoever answers in its place
constexpr int kLast = 182;                                      // days from the first of the quarter after which nobody asks it any more, as for a player
uint32_t named(const std::string& s) { uint32_t h = 2166136261u; for (char c : s) h = (h ^ uint8_t(c)) * 16777619u; return h & 0x7fffffff; }
}  // namespace

// How hard a line that is, from -10 (it gives way, saves, leaves friends alone) to 10 (it arms, binds itself, frightens others).
int edge(const Data::Matter& m, int answer) {
    int s = 0;                                                  // quarters of a point
    for (auto& e : m.answers[size_t(answer)].effects) switch (e.kind) {
        case Effect::Pace: s += e.a == m.power ? e.value : e.value / 2; break;
        case Effect::Word: s += e.value; break;
        case Effect::Will: s += e.value * 4; break;
        case Effect::Alarm: s += e.value; break;
        case Effect::Stake: s += e.value; break;
        case Effect::Press: s -= 20; break;
        case Effect::Send: s += e.value * 2; break;
        case Effect::Rest: s -= 8; break;
        case Effect::Call: s += e.value * 4; break;
        default: break;
    }
    return std::clamp(s / 4, -10, 10);
}
int States::temper(int p) const { return std::clamp(spread(p, 1, 0, 70), -140, 140) * 10 / 70; }

// The questions that lie before its council today.
std::vector<int> States::sits(int p) const {
    std::vector<int> l;
    if (p < 0 || p == player || last_.side[p].beaten) return l;
    const int today = last_.day;
    for (size_t i = 0; i < data->matters.size(); ++i) {
        const auto& m = data->matters[i];
        if (m.power != p || m.letter || m.other || m.kept || settled_[i] || m.from + 91 <= begins_ || today >= m.from + kLast || (player >= 0 && his(m))) continue;
        if (today >= m.from + int(roll(p, 970, int(named(m.id))) % kSits) && holds(m.needs, last_) && askable(int(i))) l.push_back(int(i));
    }
    return l;
}
// What speaks for that answer by the rules, tenths of points. -1: to leave it as it is, where history's answer is not among them.
int States::speaks(int matter, int answer) const {
    const auto& m = data->matters[size_t(matter)];
    return (answer == m.star ? kHistory : 0) + (answer < 0 ? 0 : temper(m.power) * edge(m, answer) * kTemper / 10);
}
void States::resolve(int matter, int answer) {
    const auto& m = data->matters[size_t(matter)];
    if (settled_[size_t(matter)] || m.power == player) return;
    if (answer >= 0 && (size_t(answer) >= m.answers.size() || !offered(matter, answer))) answer = -1;
    settled_[size_t(matter)] = answer < 0 ? kLeft : uint8_t(answer + 1);
    if (answer < 0 || answer == m.star) return;
    const auto& a = m.answers[size_t(answer)];
    // What others see of it is news; what it orders in its own works and barracks is not.
    const bool seen_ = std::any_of(a.effects.begin(), a.effects.end(), [](auto& e) { return e.kind == Effect::Word || e.kind == Effect::Press || e.kind == Effect::Alarm || e.kind == Effect::Call || e.kind == Effect::Renounce || e.kind == Effect::Done; });
    if (seen_) act(What::Told, m.power, -1, -1, -1, The(m.power) + " has decided. " + m.topic + ": " + a.word);
    for (auto& e : a.effects) effect(e, m.power);
}
// The answers open to it, each with its points; -1 is to leave it as it is, where history's answer is not among them.
std::vector<std::pair<int, int>> States::answers(int matter) const {
    const auto& m = data->matters[size_t(matter)];
    std::vector<std::pair<int, int>> table;
    for (int a = m.star < 0 ? -1 : 0; a < int(m.answers.size()); ++a) if (a < 0 || offered(matter, a)) table.push_back({a, speaks(matter, a)});
    return table;
}
// One of them, softly by its points: ten points more are e times as likely. The throw hangs on the world and the question alone: with other points it is the same throw.
int States::thrown(const std::vector<std::pair<int, int>>& table, uint32_t dice) {
    int top = INT32_MIN;
    for (auto& [a, n] : table) top = std::max(top, n);
    int64_t all = 0;
    for (auto& [a, n] : table) all += less((top - n + 5) / 10);
    int64_t at = int64_t(dice) * all >> 32;
    for (auto& [a, n] : table) if ((at -= less((top - n + 5) / 10)) < 0) return a;
    return table.empty() ? -1 : table.back().first;
}
uint32_t States::dice(int matter) const { const auto& m = data->matters[size_t(matter)]; return roll(m.power, 971, int(named(m.id))); }
void States::councils() {
    if (council == Council::History && !guided) return;
    for (int p = 0; p < int(data->powers.size()); ++p) for (int i : sits(p)) {
        const auto& m = data->matters[size_t(i)];
        if (guided.has(p) && last_.day < m.from + int(roll(p, 970, int(named(m.id))) % kSits) + kWaits) continue;
        resolve(i, council == Council::History ? m.star : thrown(answers(i), dice(i)));
    }
}

// A word about one government in one crisis, in the place of the throw for it: what it thinks of this demand, beside what can be reckoned. Tenths of points, as long as it holds.
void States::advise(int p, int question, int points, int days) {
    std::erase_if(voices, [&](auto& w) { return w.until <= last_.day || (w.who == p && w.question == question); });
    voices.push_back({int8_t(p), int16_t(question), int16_t(std::clamp(points, -200, 200)), last_.day + days});
}
States::Firmness States::firmness(int p, int q) const {
    const Crisis& c = crises_[size_t(q)];
    const int thrown_ = spread(p, 2, q * 4096 + (c.opened & 4095), 40);
    return {sum(p, q).firm() - takes(p, q, thrown_), thrown_};
}
int States::takes(int p, int question, int dice) const {
    for (auto& w : voices) if (w.who == p && w.question == question && w.until > last_.day) return w.points;
    return dice;
}
}  // namespace states
