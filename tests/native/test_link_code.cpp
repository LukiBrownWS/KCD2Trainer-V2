#include "test.hpp"

#include "data/link_code.hpp"

TEST(link_code_maps_bytes_to_crockford_base32) {
    const unsigned char bytes[10] = {0, 1, 31, 32, 255, 10, 11, 18, 22, 29};
    // 0->0 1->1 31->Z 32->0 255->Z(31) 10->A 11->B 18->J 22->P 29->X
    CHECK_EQ(kt::make_link_code(bytes, 10), std::string("01Z0ZABJPX"));
}

TEST(link_code_validation) {
    CHECK(kt::is_valid_link_code("01Z0ZABJPX"));
    CHECK(!kt::is_valid_link_code("01Z0ZABJP"));    // too short
    CHECK(!kt::is_valid_link_code("01Z0ZABJPXX"));  // too long
    CHECK(!kt::is_valid_link_code("01Z0ZABJPI"));   // I is not in Crockford base32
    CHECK(!kt::is_valid_link_code("01z0zabjpx"));   // codes are generated upper-case only
}

TEST(link_code_requires_ten_bytes) {
    const unsigned char bytes[3] = {1, 2, 3};
    CHECK_EQ(kt::make_link_code(bytes, 3), std::string());
}
