// kt_v2_native_tests [--require <test name>]...
// Exit code: 0 = tests passed and none failed (skips are listed), 1 = a failure or a required test that did not
// run, 2 = nothing passed, 3 = bad arguments.
#include <cstring>

#include "test.hpp"

int main(int argc, char** argv) {
    std::vector<std::string> required;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--require") == 0 && i + 1 < argc) {
            required.push_back(argv[++i]);
        } else {
            std::fprintf(stderr, "usage: kt_v2_native_tests [--require <test name>]...\n");
            return 3;
        }
    }
    const kt_test::Report r = kt_test::run_cases(kt_test::registry(), required, stdout);
    if (!r.skipped.empty()) {
        std::printf("\nSKIPPED - not verified by this run:\n");
        for (const auto& s : r.skipped) std::printf("  %s\n", s.c_str());
    }
    std::printf("%s\n", r.summary().c_str());
    return r.exit_code();
}
