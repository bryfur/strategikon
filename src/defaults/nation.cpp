#include "nation/industry.hpp"
namespace nation {
// Standalone reports track trained replacements (line 0), then material stocks.
void Economy::echo() {
    for (Echo& k : echoes_) {
        if (k.came >= 0 || day_ < k.day) continue;
        if (!k.line) k.came = trained() * 1000;
        else if (k.line > 0 && k.line <= kMats && !months_.empty())
            k.came = months_.back().stock[k.line - 1];
    }
}
}
