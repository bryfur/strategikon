// A tiny headless game. Each morning the island council assigns coastguards
// using reports of raiders, then moves one patrol toward its assignment.
#include <command/command.hpp>
#include <strategikon/epoch.hpp>
#include <strategikon/clock.hpp>
#include <cstdio>

int main(int argc, char** argv) {
    using Calendar = strategikon::Gregorian<1>;
    int start = Calendar::dayOf(1680, 1, 1);
    if (argc > 1 && !Calendar::read(argv[1], start)) return 2;
    const strategikon::Epoch calendar(Calendar::dateOf(start));
    std::vector<command::Place> islands(3);
    islands[0].here = 12;
    islands[0].stays = 2;
    for (int i : {1, 2}) {
        auto& island = islands[i];
        island.id = i;
        island.kind = command::Kind::Shore;
        island.aim = 300;
    }
    int time = 0, interval = 86400;
    double fraction = 1;
    bool defended = false;
    strategikon::advance(time, interval, fraction, 19 * 1440,
        [](int t) { return t + 86400; },
        [&](int t) {
            const int day = t / 86400;
            islands[1].his = day <= 10 ? 8 : 0;
            islands[2].his = day <= 10 ? 0 : 8;
            const auto plan = command::make({}, islands, 1);
            int source = -1, dest = -1;
            for (int i : {0, 1, 2}) {
                if (plan.lines[i].wants > islands[i].here) dest = i;
                if (plan.lines[i].wants < islands[i].here) source = i;
            }
            if (source >= 0 && dest >= 0) {
                --islands[source].here;
                ++islands[dest].here;
            }
            if (day == 10) defended = islands[1].here >= 8;
            std::printf("%s   harbour %d   north %d   south %d\n",
                calendar.words(day - 1).c_str(), islands[0].here, islands[1].here, islands[2].here);
            return true;
        }, [](int) { return true; }, [] { return false; });
    return time != 20 * 86400 || !defended || islands[2].here < 8 || islands[0].here < 2;
}
