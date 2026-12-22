#ifdef _WIN32
#include "data/link_code.hpp"
#include "test.hpp"

TEST(random_link_code_is_valid_and_varies) {
    const std::string a = kt::random_link_code();
    const std::string b = kt::random_link_code();
    CHECK(kt::is_valid_link_code(a));
    CHECK(kt::is_valid_link_code(b));
    CHECK(a != b);  // 50 bits: a collision here would mean the RNG is not being used
}
#endif
