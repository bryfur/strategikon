#include <navy/navy.hpp>
#include <arsenal/arsenal.hpp>
#include <physics/going.hpp>
#include <research/research.hpp>

int main() {
    navy::Book book;
    book.ports.emplace_back();
    book.ports.back().name = "Bay";
    if (book.port("Bay") != 0 || book.port("Unknown") != -1) return 3;
    arsenal::Data catalogue;
    catalogue.guns.emplace_back();
    catalogue.guns.back().nation = "*";
    catalogue.guns.back().id = "light";
    if (!catalogue.gun("islands", "light") || catalogue.gun("islands", "unknown")) return 1;

    using physics::Goer;
    if (physics::going(Goer::Foot, {.mud = 900}) >= physics::going(Goer::Foot, {})) return 2;

    auto labs = std::make_shared<research::Data>();
    labs->countries.resize(1);
    research::Research projects;
    projects.begin(labs, 0, 123);
    research::World day;
    day.of.resize(1);
    day.day = 1;
    projects.step(day);
    return projects.today() != 1;
}
