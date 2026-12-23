#include <vector>

#include "data/session_watch.hpp"
#include "test.hpp"

namespace {
kt::SessionInfo session(bool module_loaded) { return kt::classify_session(module_loaded, L"KingdomCome.exe"); }
}  // namespace

TEST(session_watch_reports_the_switch_to_multiplayer_once) {
    bool module_loaded = false;
    int probes = 0;
    kt::SessionWatch watch(session(false), [&] {
        ++probes;
        return session(module_loaded);
    });
    CHECK(!watch.poll().has_value());
    module_loaded = true;
    const auto switched = watch.poll();
    CHECK(switched.has_value());
    CHECK(switched && switched->mode == kt::GameMode::Multiplayer);
    module_loaded = false;  // never back: the multiplayer services stay
    CHECK(!watch.poll().has_value());
    CHECK_EQ(probes, 2);
}

TEST(session_watch_has_nothing_to_report_when_it_started_in_multiplayer) {
    kt::SessionWatch watch(session(true), [] { return session(true); });
    CHECK(!watch.poll().has_value());
}
