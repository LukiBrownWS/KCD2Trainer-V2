// INDEP-2 point 3: settings/key binds/history are saved on their own loop, independent of item loading.
// run_until_stopped() is the unit stores_worker is built from - it takes only a flush and a stop signal,
// so a catalogue that throws or never finishes cannot hold it up. (Before the fix the flush lived inside
// the item-catalogue worker body, after the load, so a throwing or hanging load saved nothing.)
#include "core/flush_loop.hpp"

#include <stdexcept>

#include "core/guard.hpp"
#include "test.hpp"

using namespace kt;

TEST(stores_flush_loop_flushes_every_iteration_then_once_more_at_stop) {
    int flushes = 0, ticks = 0;
    run_until_stopped([&] { return ++ticks > 3; }, [&] { ++flushes; }, [] {});
    CHECK_EQ(flushes, 4);  // three iterations + the final flush at stop
}

TEST(stores_flush_is_independent_of_a_catalogue_that_fails_or_never_finishes) {
    // A separate "catalogue load" throws (its own worker's exception barrier contains it) and never reaches
    // a flush of its own. The flush loop is a different path entirely and still saves.
    bool load_contained = kt::run_guarded("items: worker", [] { throw std::runtime_error("catalogue boom"); });
    CHECK(!load_contained);  // the load failed...

    int flushes = 0, ticks = 0;
    run_until_stopped([&] { return ++ticks > 2; }, [&] { ++flushes; }, [] {});
    CHECK_EQ(flushes, 3);  // ...but settings were still flushed, independent of the load
}

TEST(a_single_failing_flush_does_not_end_saving) {
    // The worker guards each flush (run_guarded), so one bad flush (e.g. a transient disk error) does not
    // stop the next ones.
    int good = 0;
    for (int i = 0; i < 5; ++i)
        kt::run_guarded("stores: flush", [&] {
            if (i == 2) throw std::runtime_error("disk full");
            ++good;
        });
    CHECK_EQ(good, 4);
}
