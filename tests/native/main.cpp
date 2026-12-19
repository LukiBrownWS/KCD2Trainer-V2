#include "test.hpp"

int main() {
    int run = 0;
    for (const auto& c : kt_test::registry()) {
        const int before = kt_test::failures();
        c.fn();
        ++run;
        std::printf("%s %s\n", kt_test::failures() == before ? "[ ok ]" : "[FAIL]", c.name);
    }
    std::printf("%d tests, %d failures\n", run, kt_test::failures());
    return kt_test::failures() == 0 ? 0 : 1;
}
