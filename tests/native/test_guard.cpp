#include <atomic>
#include <stdexcept>

#include "core/guard.hpp"
#include "test.hpp"

TEST(run_guarded_runs_the_body_and_reports_success) {
    int ran = 0;
    CHECK(kt::run_guarded("test", [&] { ++ran; }));
    CHECK_EQ(ran, 1);
}

TEST(draw_latch_keeps_drawing_off_after_a_failed_draw) {
    kt::DrawLatch latch;
    int drawn = 0;
    latch.draw("test", [&] { ++drawn; });
    latch.draw("test", [] { throw 1; });
    latch.draw("test", [&] { ++drawn; });
    CHECK_EQ(drawn, 1);
}

TEST(draw_latch_switches_drawing_off_after_a_failed_state_change_but_keeps_later_changes) {
    kt::DrawLatch latch;
    int drawn = 0, resized = 0;
    latch.state("test", [] { throw 1; });  // e.g. a resize that left the renderer half rebuilt
    latch.draw("test", [&] { ++drawn; });
    latch.state("test", [&] { ++resized; });  // back buffers must still be released on later resizes
    CHECK_EQ(drawn, 0);
    CHECK_EQ(resized, 1);
}

TEST(run_guarded_stops_any_exception_at_the_boundary) {
    CHECK(!kt::run_guarded("test", [] { throw std::runtime_error("boom"); }));
    CHECK(!kt::run_guarded("test", [] { throw 7; }));
}

TEST(run_guarded_counted_runs_the_body_and_stops_exceptions_with_its_own_counter) {
    std::atomic<int> counter{0};
    int ran = 0;
    CHECK(kt::run_guarded_counted("test", counter, [&] { ++ran; }));
    CHECK_EQ(ran, 1);
    CHECK_EQ(counter.load(), 0);  // a success never touches the failure counter
    CHECK(!kt::run_guarded_counted("test", counter, [] { throw std::runtime_error("boom"); }));
    CHECK_EQ(counter.load(), 1);  // one failure, counted
}

TEST(run_guarded_counted_keeps_a_separate_budget_per_counter) {
    // Two modules, two counters: each must reach the cap on its own, never sharing the other's budget.
    std::atomic<int> a{0}, b{0};
    for (int i = 0; i < kt::kGuardLogLimit + 10; ++i)
        kt::run_guarded_counted("A", a, [] { throw std::runtime_error("x"); });
    kt::run_guarded_counted("B", b, [] { throw std::runtime_error("x"); });
    CHECK_EQ(a.load(), kt::kGuardLogLimit + 10);  // A counted all of its own failures
    CHECK_EQ(b.load(), 1);                        // B is untouched by A's flood
}

TEST(draw_latch_says_once_that_drawing_has_just_been_switched_off) {
    kt::DrawLatch latch;
    CHECK(!latch.state("test", [] {}));
    CHECK(latch.state("test", [] { throw 1; }));
    CHECK(!latch.state("test", [] { throw 1; }));
}
