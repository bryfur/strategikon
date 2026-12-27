#include "navy/navy.hpp"
#include <algorithm>
namespace navy {
int Book::port(const std::string& name) const {
    for (size_t i = 0; i < ports.size(); ++i) if (ports[i].name == name) return int(i);
    return -1;
}
int Book::basin(Point p) const {
    for (size_t k = 0; k < basins.size(); ++k) {
        const auto& o = basins[k].outline;
        bool in = false;
        for (size_t i = 0, j = o.size() - 1; i < o.size(); j = i++) if ((o[i].y > p.y) != (o[j].y > p.y) && p.x < o[i].x + (double(o[j].x) - o[i].x) * (double(p.y) - o[i].y) / (double(o[j].y) - o[i].y)) in = !in;
        if (in) return int(k);
    }
    return -1;
}
// They join the others behind all that is there: when a war begins, and in one that was saved before they were counted.
void Navy::enlist() {
    if (!book || book->afar.ships.empty() || std::any_of(ships.begin(), ships.end(), [&](const Ship& s) { return s.id == book->afar.ships[0].id; })) return;
    const int first = int(ships.size()), group = int(squadrons.size());
    for (Ship s : book->afar.ships) { if (s.squadron >= 0) s.squadron += group; ships.push_back(std::move(s)); }
    for (Squadron q : book->afar.squadrons) { for (int32_t& i : q.ships) i += first; squadrons.push_back(std::move(q)); }
}
}  // namespace navy
