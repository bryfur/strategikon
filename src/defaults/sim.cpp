#include "sim/sim.hpp"
namespace sim {
int fallbackType(Usual what) {
    for (int i = 0; i < typeCount(); ++i) if (types[i].usual == what) return i;
    return 0; // A validated catalogue always contains at least one company.
}
}
