#include "contracts/companion_backoff.hpp"

namespace kt {

double companion_silence_delay(double base_seconds, double cap_seconds, int silent_answers) {
    if (cap_seconds <= base_seconds) return base_seconds;
    double delay = base_seconds;
    for (int i = 1; i < silent_answers && delay < cap_seconds; ++i) delay *= 2.0;  // stops growing at the cap, so no overflow
    return delay < cap_seconds ? delay : cap_seconds;
}

}  // namespace kt
