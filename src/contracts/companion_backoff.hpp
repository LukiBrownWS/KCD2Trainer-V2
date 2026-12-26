// How often a silent companion is asked again: the first silence waits the base interval, every further one
// twice as long, never more than the cap. The first answer of any kind (even a refusal: the companion is
// there) ends the silence, and the caller goes back to its ordinary rhythm. Pure: no clock, no I/O.
#pragma once

namespace kt {

// silent_answers: how many questions in a row got no answer, this one included (below 1 counts as 1).
double companion_silence_delay(double base_seconds, double cap_seconds, int silent_answers);

}  // namespace kt
