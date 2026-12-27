#include <strategikon/allocation.hpp>
#include <cstdlib>
#include <iostream>

using namespace strategikon;

void check(bool ok, const char* name) {
    if (!ok) {
        std::cerr << name << '\n';
        std::exit(1);
    }
}

int main() {
    // Reassign workers from two warehouses to two workshops.
    const std::vector<Pool> sites{{6, 4}, {5, 2}, {0}, {0}};
    auto value = [](std::size_t site, int workers) { return site >= 2 && workers < 2 ? 10 : 0; };
    auto freeMove = [](auto, auto) { return 0; };
    auto first = allocate(sites, 2, 1, 0, value, freeMove);
    check(first.flow(0, 2) == 2 && first.alternative[2] == 3 && first.moved == 2, "ties and budget");
    auto all = allocate(sites, 2, 20, 0, value, freeMove);
    check(all.amounts == std::vector<int>({4, 3, 2, 2}) && all.flow(1, 3) == 2, "reserves and saturation");
    auto toll = [](auto, auto dest) { return dest == 2 ? 8 : 0; };
    auto paid = allocate(sites, 2, 20, 2, value, toll);
    check(paid.moved == 2 && paid.flow(0, 3) == 2, "strictly positive gains only");
    check(allocate({}, 1, 1, 0, value, freeMove).amounts.empty(), "empty");
    check(allocate(sites, 0, 1, 0, value, freeMove).moved == 0, "zero batch");
}
