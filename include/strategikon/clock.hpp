#pragma once
#include <algorithm>

namespace strategikon {
// The host may decline a tick while a simulation is waiting for input.
// A declined tick remains pending. Notify only after committing its timestamp.
template<class Next, class Step, class Notify, class Expired>
void advance(int& seconds, int& interval, double& fraction, double minutes,
             Next next, Step step, Notify notify, Expired expired) {
    for (;;) {
        const double span = interval / 60.0;
        if (fraction * span + minutes < span) {
            fraction += minutes / span;
            return;
        }
        minutes -= (1 - fraction) * span;
        fraction = 1;
        const int to = next(seconds);
        if (to <= seconds || !step(to)) return;
        interval = to - seconds;
        seconds = to;
        fraction = 0;
        if (!notify(to)) return;
        if (expired()) minutes = std::min(minutes, 0.999 * interval / 60);
    }
}
} // namespace strategikon
