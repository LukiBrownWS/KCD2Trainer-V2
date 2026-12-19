// Tiny test harness: TEST(name) { CHECK(...); }
#pragma once
#include <type_traits>
#include <string>

#include <cstdio>
#include <functional>
#include <string>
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
inline int& failures() {
    static int count = 0;
    return count;
}
struct Reg {
    Reg(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};
inline void fail(const char* file, int line, const std::string& what) {
    ++failures();
    std::printf("  FAIL %s:%d: %s\n", file, line, what.c_str());
}

}  // namespace kt_test

#define TEST(name)                                         \
    static void name();                                    \
    static kt_test::Reg kt_reg_##name(#name, &name);       \
    static void name()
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
