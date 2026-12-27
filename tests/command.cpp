#include <command/command.hpp>
#include <algorithm>
#include <cstdio>

int main() {
    std::vector<command::Place> places(3);
    places[0].here = 100;
    for (int i : {1, 2}) {
        auto& ally = places[i];
        ally.id = int16_t(i);
        ally.kind = command::Kind::Abroad;
        ally.duty = int16_t(i * 60);
        ally.aim = 200;
        ally.beside = ally.his = 100;
        ally.sea = true;
    }
    for (int order = 0; order < 2; ++order) {
        const auto plan = command::make({}, places, 1);
        for (const auto& line : plan.lines) {
            if (line.id == 1 && line.wants != 10) return 1;
            if (line.id == 2 && line.wants != 30) return 1;
            std::puts(command::because(line, {}).c_str());
        }
        std::swap(places[1], places[2]);
    }
    std::string error;
    std::vector<command::Doctrine> doctrines;
    return command::read("", doctrines, error) || error.empty();
}
