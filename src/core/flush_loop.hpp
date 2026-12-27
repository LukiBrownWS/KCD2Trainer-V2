// INDEP-2: settings, key binds and history are saved on their own loop, decoupled from item loading.
// They used to be written only by the item-catalogue worker, after it finished loading - so a load that
// threw or never finished meant nothing was saved for the rest of the session. This is the small testable
// unit stores_worker is built from: flush on each iteration until stopped, then once more. The sleep is
// injected so a test needs no real waiting. It takes a flush and a stop signal only - no load step is part
// of it, which is exactly why a slow or failing catalogue cannot hold it up.
#pragma once

namespace kt {

template <class Stopped, class Flush, class Sleep>
void run_until_stopped(Stopped stopped, Flush flush, Sleep sleep) {
    while (!stopped()) {
        flush();
        sleep();
    }
    flush();  // a final flush at stop keeps the end-of-session save
}

}  // namespace kt
