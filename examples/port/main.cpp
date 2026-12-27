#include <nation/industry.hpp>
#include <sim/sim.hpp>
#include <states/states.hpp>
#include <strategikon/production.hpp>
#include <array>
#include <cstdio>

int main() {
    int day = -1;
    if (!nation::readDate("1680-01-01", day) || day != 0) return 1;
    states::Data powers;
    states::Power coast;
    coast.id = "CO", coast.name = "Coast";
    if (powers.add(coast) < 0) return 2;

    std::string error;
    if (!sim::define("name\trange\tminutes\nflintlock\t120\t20\n", "name\n",
            "company_type\tnation\tbranch\tmen\tmarch\tassault\tweapons\ttypical\n"
            "watch\tCO\tRifle\t40\t4\t2\tflintlock:40\trifle\n", error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 3;
    }
    const int guard = sim::usualType("CO", sim::Usual::Rifle);
    if (guard < 0 || guard != sim::fallbackType(sim::Usual::Rifle)) return 4;
    enum { Timber, Canvas, Labour, Cutters };
    std::array<int64_t, 4> port{15, 8, sim::types[guard].men, 0};
    const strategikon::production::Recipe shipyard{
        5, {{Timber, 4}, {Canvas, 2}, {Labour, 12}}, {{Cutters, 1}}
    };
    auto made = strategikon::production::run(port, shipyard);
    std::printf("%s built %lld cutters on %s.\n", coast.name.c_str(),
                static_cast<long long>(port[Cutters]), calendar::words(day).c_str());
    return !made.valid || port[Cutters] != 3;
}
