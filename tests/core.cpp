#include <strategikon/operations.hpp>
#include <strategikon/dialogs.hpp>
#include <strategikon/paged.hpp>
#include <strategikon/search.hpp>
#include <strategikon/workers.hpp>
#include <array>
#include <strategikon/archive.hpp>
#include <strategikon/epoch.hpp>
#include <strategikon/clock.hpp>
#include <strategikon/pace.hpp>
#include <strategikon/resources.hpp>
#include <strategikon/savefile.hpp>
#include <strategikon/sharp.hpp>
#include <strategikon/stroke.hpp>
#include <strategikon/ui.hpp>
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #x); return 1; } } while (false)

int main() {
    {
        using namespace strategikon::orders;
        std::vector<Operation> book{{1, 12, {{3, 4, 10}, {5, 6, 20}}}};
        auto& op = book.front();
        op.members[0].observe(Assignment::Blocked, 15);
        CHECK(op.live() && op.count(Assignment::Blocked) == 1);
        op.members[0].observe(Assignment::Reached, 18, 24);
        CHECK(op.finished() == -1);
        supersede(book, 3, 40);
        supersede(book, 5, 25, 28);
        CHECK(op.finished() == 28 && op.losses() == 13);
        CHECK(!op.live() && op.count(Assignment::Reached) == 1);
        CHECK(op.members[0].loss == 8 && op.members[1].loss == 5);
    }
    using namespace strategikon;
    using Calendar = Gregorian<1800>;
    static_assert(Calendar::dayOf(1800, 1, 1) == 0);
    static_assert(Calendar::dateOf(-1).year == 1799 && Calendar::monthOf(-1) == -1);
    static_assert(Calendar::daysIn(1900, 2) == 28 && Calendar::daysIn(2000, 2) == 29);
    for (int day = -1000; day < 150000; ++day)
        CHECK(Calendar::dayOf(Calendar::dateOf(day)) == day);

    constexpr Epoch scenario({2000, 2, 29});
    static_assert(scenario.dayOf({2000, 2, 28}) == -1);
    static_assert(scenario.dateOf(1).month == 3 && scenario.dateOf(1).day == 1);

    int now = 0, interval = 60, count = 0;
    double fraction = 1;
    auto run = [&](double minutes, bool ready, bool expired) {
        advance(now, interval, fraction, minutes, [](int t) { return t + 60; },
                [&](int) { return ready; }, [&](int t) { ++count; return t != 180; },
                [&] { return expired; });
    };
    run(10, false, false);
    CHECK(now == 0 && fraction == 1 && !count);
    run(10, true, true);
    CHECK(now == 60 && count == 1 && fraction < 1);
    run(10, true, false);
    CHECK(now == 180 && count == 3 && fraction == 0);

    using Flags = Set<131, struct Tag>;
    Flags flags{0, 63, 64, 130};
    std::vector<int> grid{1, 1, 2, 3, 3};
    archive::Writer writer;
    writer.number(flags);
    writer.runs(grid);
    const auto* start = writer.out.data();
    for (std::size_t i = 0; i <= writer.out.size(); ++i) {
        archive::Reader reader(start, start + i);
        Flags result;
        std::vector<int> cells(grid.size());
        reader.number(result);
        reader.runs(cells);
        CHECK(reader.ok == (i == writer.out.size()));
        if (reader.ok) CHECK(result == flags && cells == grid && reader.p == reader.end);
    }
    savefile::File file, restored;
    file.parts.push_back({"terrain", writer.out});
    auto bytes = savefile::pack(file);
    std::string error;
    CHECK(savefile::unpack(bytes, restored, error));
    CHECK(restored.find("terrain") && restored.find("terrain")->bytes == writer.out);
    constexpr savefile::Signature islands{'I', 'S', 'L', 'A', 'N', 'D', 'S', '\n'};
    const auto other = savefile::pack(file, islands);
    CHECK(!savefile::unpack(other, restored, error));
    CHECK(savefile::unpack(other, restored, error, islands));
    CHECK(!savefile::unpack(bytes, restored, error, islands));
    bytes.back() ^= 1;
    CHECK(!savefile::unpack(bytes, restored, error));
    CHECK(restored.find("terrain")->bytes == writer.out);

    for (int a = 0; a <= 5; ++a) for (int b = 0; b <= 5; ++b) for (int supply = 0; supply <= 12; ++supply) {
        int64_t want[] = {a, b}, granted[2];
        int weights[] = {1, 1};
        const auto left = resources::divide(want, weights, 2, supply, granted);
        CHECK(left == std::max(0, supply - a - b));
        CHECK(granted[0] + granted[1] + left == supply);
        CHECK(granted[0] <= a && granted[1] <= b);
        if (a && b && supply == 1) CHECK(granted[0] == 1);
    }
    int64_t needs[] = {1, 10, 10}, got[3];
    int weights[] = {4, 1, 1};
    CHECK(resources::divide(needs, weights, 3, 9, got) == 0);
    CHECK(got[0] == 1 && got[1] == 4 && got[2] == 4);
    CHECK(orders::length({{0, 0}, {3, 4}}) == 5);

    Paged<int> tiles;
    tiles.assign(16384);
    tiles.at(8192) = 42;
    CHECK(tiles[8192] == 42 && tiles[0] == 0 && tiles[4096] == 0);
    tiles.assign(4096);
    CHECK(tiles[0] == 0);

    Search search;
    auto edges = [](int node, auto visit) {
        if (node == 0) { visit(2, 1, 2); visit(1, 1, 1); visit(3, 6, 3); }
        if (node == 1 || node == 2) visit(3, 1, node);
    };
    auto goal = [](int n) { return n == 3; };
    auto zero = [](int) { return 0.f; };
    CHECK(search.find(4, 0, zero, goal, edges, 0).found == 3);
    CHECK(search.direction(3) == 1);
    CHECK(search.find(4, 0, zero, goal, edges, 0, 1).found < 0);
    CHECK(search.find(5, 4, zero, goal, edges, 0).nearest == 4);

    Workers workers;
    std::array<std::atomic<int>, 37> visits{};
    for (int round = 0; round < 100; ++round)
        workers.run(visits.size(), round % 5, [&](std::size_t i) { ++visits[i]; });
    for (auto& count : visits) CHECK(count == 100);
}
