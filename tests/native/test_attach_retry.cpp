#include "test.hpp"

#include <string>
#include <vector>

#include "engine/attach_retry.hpp"

TEST(attach_retry_stops_on_first_success) {
    int calls = 0, sleeps = 0;
    std::vector<std::string> logged;
    const auto r = kt::run_bounded_retry(
        10, [&](std::string& why) { ++calls; why = "not yet"; return calls == 3; }, [&] { ++sleeps; },
        [] { return false; }, [&](int, const std::string& why) { logged.push_back(why); });
    CHECK(r.succeeded);
    CHECK_EQ(r.attempts, 3);
    CHECK_EQ(calls, 3);
    CHECK_EQ(sleeps, 2);
    CHECK_EQ(logged.size(), static_cast<std::size_t>(1));  // "not yet" logged once, not twice
}

TEST(attach_retry_logs_only_when_reason_changes) {
    int calls = 0;
    std::vector<std::string> logged;
    const auto r = kt::run_bounded_retry(
        6,
        [&](std::string& why) {
            ++calls;
            why = calls <= 2 ? "a" : (calls <= 4 ? "b" : "a");
            return false;
        },
        [] {}, [] { return false; }, [&](int, const std::string& why) { logged.push_back(why); });
    CHECK(!r.succeeded);
    CHECK_EQ(r.attempts, 6);
    CHECK_EQ(r.last_why, std::string("a"));
    CHECK_EQ(logged.size(), static_cast<std::size_t>(3));  // a, b, a
}

TEST(attach_retry_honours_stop_request) {
    int calls = 0;
    const auto r = kt::run_bounded_retry(
        100, [&](std::string& why) { ++calls; why = "x"; return false; }, [] {}, [&] { return calls >= 2; },
        [](int, const std::string&) {});
    CHECK(!r.succeeded);
    CHECK(r.stopped);
    CHECK_EQ(calls, 2);
}
