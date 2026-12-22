// Bounded retry with log-on-change, for GameEngine::attach(). Evidence (docs/KNOWN_ISSUES.md, MP
// test 2026-12-22): gEnv's script-system/console members are only populated ~25 s after our DLL
// is injected under KCD:MP (~11 s in V1's single-player log), so a 1 s budget can never succeed.
// Pure template: the attempt, the sleep, the stop check and the log sink are all injected.
#pragma once
#include <string>

namespace kt {

struct RetryResult {
    bool succeeded = false;
    bool stopped = false;
    int attempts = 0;
    std::string last_why;
};

template <class Attempt, class SleepFn, class StopFn, class LogFn>
RetryResult run_bounded_retry(int max_attempts, Attempt&& attempt, SleepFn&& sleep_between, StopFn&& should_stop,
                              LogFn&& log_reason_change) {
    RetryResult r;
    std::string last_logged;
    bool logged_any = false;
    for (int i = 1; i <= max_attempts; ++i) {
        std::string why;
        r.attempts = i;
        if (attempt(why)) {
            r.succeeded = true;
            r.last_why.clear();
            return r;
        }
        r.last_why = why;
        if (!logged_any || why != last_logged) {
            log_reason_change(i, why);
            last_logged = why;
            logged_any = true;
        }
        if (should_stop()) {
            r.stopped = true;
            return r;
        }
        if (i < max_attempts) sleep_between();
    }
    return r;
}

}  // namespace kt
