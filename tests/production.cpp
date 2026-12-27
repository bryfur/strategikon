#include <strategikon/production.hpp>
#include <array>

using namespace strategikon::production;
int main() {
    enum { Timber, Iron, Tools, Work, Boats, Scraps };
    std::array<int64_t, 6> port{30, 8, 0, 15, 0, 0};
    const Recipe forge{6, {{Iron, 2}, {Work, 1}}, {{Tools, 1}, {Scraps, 2}}};
    const Recipe yard{10, {{Timber, 7}, {Tools, 1}, {Work, 3}}, {{Boats, 1}}};
    auto result = run(port, forge);
    if (!result.valid || result.batches != 4 || port[Scraps] != 8) return 1;
    if (run(port, yard).batches != 3 || port[Tools] != 1 || port[Timber] != 9) return 2;
    const auto before = port;
    if (run(port, yard).batches || port != before) return 3;
    if (run(port, {1, {{Work, 1}, {Work, 1}}, {{Iron, 1}}}).valid ||
        run(port, {1, {}, {{6, 5}}}).valid ||
        run(port, {1, {}, {{Timber, -1}}}).valid || port != before) return 4;
    const auto limit = std::numeric_limits<int64_t>::max();
    port[Iron] = limit - 3;
    if (run(port, {limit, {}, {{Iron, 2}}}).batches != 1 || port[Iron] != limit - 1) return 5;
    if (run(port, {limit, {{Iron, 1}}, {{Iron, 2}}}).batches != 1 || port[Iron] != limit) return 6;
    int64_t quantity = 3500;
    if (constrain(quantity, 10, 3, 1000) || !constrain(quantity, 9, 3, 1000) || quantity != 3000) return 7;
}
