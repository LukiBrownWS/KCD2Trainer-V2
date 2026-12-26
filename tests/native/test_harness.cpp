// The harness itself: a test that checked nothing must never be reported, counted or exit as passed.
#include <stdexcept>
#include <string>
#include <vector>

#include "test.hpp"

namespace {
void passes() { CHECK(true); }
void throws_length_error() { throw std::length_error("basic_string::_M_create"); }
void fails_twice() {
    CHECK(1 == 2);
    CHECK_EQ(1, 2);
}
void skips() { SKIP("no server requested"); }
void fails_then_skips() {
    CHECK(false);
    SKIP("too late to skip");
}
kt_test::Report run(const std::vector<kt_test::Case>& cases, const std::vector<std::string>& required = {}) {
    return kt_test::run_cases(cases, required, nullptr);  // nullptr: the nested run prints nothing
}
}  // namespace

TEST(harness_counts_pass_fail_and_skip_separately) {
    const auto r = run({{"a", &passes}, {"b", &fails_twice}, {"c", &skips}, {"d", &passes}});
    CHECK_EQ(r.pass, 2);
    CHECK_EQ(r.fail, 1);  // tests, not failed checks
    CHECK_EQ(r.skip, 1);
    CHECK_EQ(r.exit_code(), 1);
    CHECK_EQ(r.summary(), std::string("4 tests: 2 PASS, 1 FAIL, 1 SKIP"));
}

TEST(harness_skip_is_not_a_failure_but_keeps_its_reason) {
    const auto r = run({{"a", &passes}, {"c", &skips}});
    CHECK_EQ(r.exit_code(), 0);
    CHECK_EQ(r.skipped.size(), std::size_t(1));
    CHECK_EQ(r.skipped.at(0), std::string("c: no server requested"));
}

TEST(harness_failed_check_wins_over_a_later_skip) {
    const auto r = run({{"a", &passes}, {"d", &fails_then_skips}});
    CHECK_EQ(r.fail, 1);
    CHECK_EQ(r.skip, 0);
    CHECK_EQ(r.exit_code(), 1);
}

TEST(harness_run_that_passed_nothing_is_not_a_success) {
    CHECK_EQ(run({{"c", &skips}}).exit_code(), 2);
    CHECK_EQ(run({}).exit_code(), 2);
}

TEST(harness_required_test_must_run_and_pass) {
    CHECK_EQ(run({{"a", &passes}, {"c", &skips}}, {"a"}).exit_code(), 0);
    const auto skipped = run({{"a", &passes}, {"c", &skips}}, {"c"});
    CHECK_EQ(skipped.fail, 1);
    CHECK_EQ(skipped.skip, 0);
    CHECK_EQ(skipped.exit_code(), 1);
    CHECK_EQ(run({{"a", &passes}}, {"renamed_or_missing"}).exit_code(), 1);
}

TEST(harness_a_test_that_throws_is_a_failure_and_the_suite_goes_on) {
    // A test whose body throws must be reported as a failure that names the test, not abort the whole
    // binary and hide every test after it. The passing test that follows still runs.
    const auto r = run({{"a", &passes}, {"t", &throws_length_error}, {"b", &passes}});
    CHECK_EQ(r.pass, 2);
    CHECK_EQ(r.fail, 1);
    CHECK_EQ(r.skip, 0);
    CHECK_EQ(r.exit_code(), 1);
}

TEST(harness_nested_run_does_not_leak_into_the_outer_test) {
    const int before = kt_test::failures();
    run({{"b", &fails_twice}, {"c", &skips}});
    CHECK_EQ(kt_test::failures(), before);
}
