#include "navy/navy.hpp"
namespace navy {
void Navy::trade(const Shore& s) { tradeRoutes(s); }
bool Navy::friendly(const Shore& s, uint8_t nation, int port) const {
    const Port& p = book->ports[size_t(port)];
    return p.station ? !p.power || s.lets(nation, p.power) : s.lets(nation, holder(s, p));
}
uint64_t Navy::shut(const Shore& s, uint8_t nation) const {
    uint64_t out = 0;
    for (size_t i = 0; i < book->water.passages.size() && i < 64; ++i) {
        const Passage& p = book->water.passages[i];
        for (auto& o : p.owners) for (int n = 1; n < here_; ++n) if (book->nations[size_t(n)] == o) {
            if (s.enemies(uint8_t(n), nation) && !s.fallen[size_t(n)]) out |= 1ull << i;
        }
    }
    return out;
}
}
