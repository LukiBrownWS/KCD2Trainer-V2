// INDEP-2: the per-frame tick runs several independent modules; one throwing must not skip the others,
// and its failure must be logged with that module's name, not swallowed. These tests drive TickSequence,
// the exact unit on_main_tick() is built from (it builds a TickSequence of the real modules and calls
// run()), not run_guarded() on its own.
#include "core/tick_sequence.hpp"

#include <stdexcept>
#include <string>
#include <vector>

#include "core/log.hpp"
#include "test.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

using namespace kt;

namespace {
// Captures everything the trainer logs for the duration of its life into a temp file, then reads it back.
// kt::log is a global sink; the native test binary never opens it otherwise, so this is self-contained.
struct LogCapture {
#ifdef _WIN32
    std::wstring path;
    LogCapture() {
        wchar_t tmp[MAX_PATH] = {};
        GetTempPathW(MAX_PATH, tmp);
        path = std::wstring(tmp) + L"kt_tick_seq_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
               std::to_wstring(GetTickCount64()) + L".log";
        kt::log::open(path);
    }
    ~LogCapture() {
        kt::log::close();
        DeleteFileW(path.c_str());
    }
    std::string text() const {
        kt::log::close();  // release the write handle first, then read the whole file back
        std::string out;
        if (FILE* f = _wfopen(path.c_str(), L"rb")) {
            char buf[4096];
            size_t n;
            while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
            std::fclose(f);
        }
        return out;
    }
#else
    std::string text() const { return {}; }
#endif
};
bool has(const std::string& s, const char* x) { return s.find(x) != std::string::npos; }
}  // namespace

TEST(tick_sequence_runs_every_module_even_when_one_throws) {
    int a = 0, c = 0, b = 0;
    TickSequence seq;
    seq.add("module A", [&](double) { ++a; });
    seq.add("module B", [&](double) { ++b; throw std::runtime_error("boom in B"); });
    seq.add("module C", [&](double) { ++c; });

    seq.run(1.0);
    // The throwing module ran, and so did the modules before AND after it in the same frame.
    CHECK_EQ(a, 1);
    CHECK_EQ(b, 1);
    CHECK_EQ(c, 1);

    // The next tick still runs all three - a throw does not latch the sequence off.
    seq.run(2.0);
    CHECK_EQ(a, 2);
    CHECK_EQ(b, 2);
    CHECK_EQ(c, 2);
}

TEST(tick_sequence_logs_the_failing_module_by_name_with_its_error) {
    LogCapture log;
    TickSequence seq;
    seq.add("tick: player features", [](double) { throw std::runtime_error("lua blew up"); });
    seq.add("tick: esp", [](double) {});
    seq.run(1.0);
    const std::string text = log.text();
#ifdef _WIN32
    CHECK(has(text, "tick: player features"));  // the module name is in the log line
    CHECK(has(text, "lua blew up"));             // and the exception's message
    CHECK(!has(text, "tick: esp"));              // the module that did not throw is not logged as a failure
#else
    SKIP("log capture is Win32-only");
#endif
}

TEST(tick_sequence_keeps_a_separate_log_budget_per_module_and_stops_flooding) {
    LogCapture log;
    int healthy = 0;
    TickSequence seq;
    seq.add("tick: noisy", [](double) { throw std::runtime_error("every frame"); });
    seq.add("tick: healthy", [&](double) { ++healthy; });
    // Far more frames than the per-module log budget (kGuardLogLimit).
    const int frames = kGuardLogLimit + 50;
    for (int i = 0; i < frames; ++i) seq.run(static_cast<double>(i));

    // The healthy module ran on every single frame despite its neighbour throwing each time.
    CHECK_EQ(healthy, frames);
#ifdef _WIN32
    const std::string text = log.text();
    // Count how many "exception stopped" lines the noisy module produced: capped, not one per frame.
    int stopped_lines = 0;
    for (size_t p = text.find("exception stopped"); p != std::string::npos; p = text.find("exception stopped", p + 1))
        ++stopped_lines;
    CHECK_EQ(stopped_lines, kGuardLogLimit);     // exactly the first few, then no more
    CHECK(has(text, "further exceptions suppressed"));  // but it says once that it has gone quiet - not silent
#endif
}
