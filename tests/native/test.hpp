// Tiny test harness: TEST(name) { CHECK(...); }  A test that cannot run here says SKIP("why") - never a bare
// `return`, which would count as passed without having checked anything.
#pragma once
#include <algorithm>
#include <cstdio>
#include <exception>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace kt_test {

struct Case {
    const char* name;
    void (*fn)();
};
inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

// The test that is running now.
struct State {
    int failures = 0;  // failed checks
    bool skipped = false;
    std::string skip_reason;
    std::FILE* out = stdout;  // nullptr: print nothing (the harness's own tests)
};
inline State& state() {
    static State s;
    return s;
}
inline int& failures() { return state().failures; }

struct Reg {
    Reg(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};
inline void fail(const char* file, int line, const std::string& what) {
    ++failures();
    if (state().out) std::fprintf(state().out, "  FAIL %s:%d: %s\n", file, line, what.c_str());
}
inline void skip(std::string reason) {
    state().skipped = true;
    state().skip_reason = std::move(reason);
}

struct Report {
    int pass = 0, fail = 0, skip = 0;  // tests, not checks; every test is in exactly one of them
    std::vector<std::string> skipped;  // "name: reason"

    std::string summary() const {
        return std::to_string(pass + fail + skip) + " tests: " + std::to_string(pass) + " PASS, " +
               std::to_string(fail) + " FAIL, " + std::to_string(skip) + " SKIP";
    }
    // 0: something passed and nothing failed; 1: a failure; 2: nothing passed, so nothing was verified.
    int exit_code() const { return fail > 0 ? 1 : pass > 0 ? 0 : 2; }
};

// `required`: names that must run and pass - skipped or missing is a failure (scripts/live_companion.sh).
inline Report run_cases(const std::vector<Case>& cases, const std::vector<std::string>& required, std::FILE* out) {
    const State outer = state();
    Report r;
    std::vector<std::string> missing = required;
    for (const auto& c : cases) {
        state() = State{};
        state().out = out;
        std::string threw;
        try {
            c.fn();
        } catch (const std::exception& e) {
            threw = e.what();
        } catch (...) {
            threw = "unknown exception";
        }
        const bool is_required = std::find(required.begin(), required.end(), c.name) != required.end();
        missing.erase(std::remove(missing.begin(), missing.end(), std::string(c.name)), missing.end());
        const char* tag = "[PASS]";
        std::string note;
        if (!threw.empty()) {  // a test that throws out of its body never counts as passed
            tag = "[FAIL]";
            note = " - threw: " + threw;
            ++r.fail;
        } else if (state().failures > 0) {
            tag = "[FAIL]";
            ++r.fail;
        } else if (state().skipped) {
            note = " - " + state().skip_reason;
            if (is_required) {
                tag = "[FAIL]";
                note = " - required, but skipped" + note;
                ++r.fail;
            } else {
                tag = "[SKIP]";
                ++r.skip;
                r.skipped.push_back(std::string(c.name) + ": " + state().skip_reason);
            }
        } else {
            ++r.pass;
        }
        if (out) {
            std::fprintf(out, "%s %s%s\n", tag, c.name, note.c_str());
            std::fflush(out);  // so a later crash cannot leave this line buffered and mislead where it was
        }
    }
    for (const auto& name : missing) {
        ++r.fail;
        if (out) std::fprintf(out, "[FAIL] %s - required, but there is no such test\n", name.c_str());
    }
    state() = outer;
    return r;
}

}  // namespace kt_test

#define TEST(name)                                         \
    static void name();                                    \
    static kt_test::Reg kt_reg_##name(#name, &name);       \
    static void name()
// Ends the test as SKIP. Use it in the test's own body (in a lambda it would only leave the lambda).
#define SKIP(reason)              \
    do {                          \
        kt_test::skip(reason);    \
        return;                   \
    } while (0)
namespace kt_test {
template <class T>
std::string show(const T& v) {
    if constexpr (std::is_convertible_v<T, std::string>) return "\"" + std::string(v) + "\"";
    else return std::to_string(v);
}
}  // namespace kt_test
#define CHECK(cond)                                                  \
    do {                                                             \
        if (!(cond)) kt_test::fail(__FILE__, __LINE__, #cond);       \
    } while (0)
#define CHECK_EQ(a, b)                                                                                         \
    do {                                                                                                       \
        auto kt_a = (a);                                                                                       \
        auto kt_b = (b);                                                                                       \
        if (!(kt_a == kt_b))                                                                                   \
            kt_test::fail(__FILE__, __LINE__, std::string(#a " == " #b) + " (" + kt_test::show(kt_a) + " vs " + \
                                                  kt_test::show(kt_b) + ")");                                 \
    } while (0)
