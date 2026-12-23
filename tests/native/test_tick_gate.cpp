#include <atomic>
#include <chrono>
#include <thread>

#include "core/tick_gate.hpp"
#include "test.hpp"

TEST(tick_gate_close_waits_for_the_tick_that_is_running_and_refuses_later_ones) {
    kt::TickGate gate;
    std::atomic<bool> inside{false}, finished{false};
    std::thread tick([&] {
        const auto pass = gate.enter();
        CHECK(static_cast<bool>(pass));
        inside = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        finished = true;
    });
    while (!inside) std::this_thread::yield();
    CHECK(gate.close(std::chrono::milliseconds(2000)));
    CHECK(finished.load());
    tick.join();
    CHECK(!static_cast<bool>(gate.enter()));
}

TEST(tick_gate_allows_a_recursive_tick_and_gives_up_on_a_stuck_one) {
    kt::TickGate gate;
    const auto outer = gate.enter();
    const auto inner = gate.enter();  // the engine re-entering the tick from inside a script call
    CHECK(static_cast<bool>(outer));
    CHECK(static_cast<bool>(inner));
    CHECK(!gate.close(std::chrono::milliseconds(20)));
}

TEST(tick_gate_drain_waits_past_one_timeout_until_the_tick_leaves_or_the_caller_gives_up) {
    kt::TickGate gate;
    std::atomic<bool> inside{false};
    std::thread tick([&] {
        const auto pass = gate.enter();
        inside = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    });
    while (!inside) std::this_thread::yield();
    CHECK(!gate.drain(std::chrono::milliseconds(10), [] { return true; }));  // asked to give up
    CHECK(gate.drain(std::chrono::milliseconds(10), [] { return false; }));
    tick.join();
}
