#include <stdexcept>

#include "core/guard.hpp"
#include "test.hpp"

TEST(run_guarded_runs_the_body_and_reports_success) {
    int ran = 0;
    CHECK(kt::run_guarded("test", [&] { ++ran; }));
    CHECK_EQ(ran, 1);
}

TEST(run_guarded_stops_any_exception_at_the_boundary) {
    CHECK(!kt::run_guarded("test", [] { throw std::runtime_error("boom"); }));
    CHECK(!kt::run_guarded("test", [] { throw 7; }));
}
