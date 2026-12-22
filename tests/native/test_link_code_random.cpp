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

#ifdef _WIN32
TEST(random_request_id_is_32_hex_and_varies) {
    const std::string a = kt::random_request_id();
    const std::string b = kt::random_request_id();
    CHECK_EQ(a.size(), static_cast<std::size_t>(32));
    bool hex = true;
    for (char c : a) hex = hex && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
    CHECK(hex);
    CHECK(a != b);
}
#endif
