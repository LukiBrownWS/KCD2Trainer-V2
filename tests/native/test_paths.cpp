#include "test.hpp"
#include "core/paths.hpp"

TEST(app_dir_is_scoped_to_v2_so_it_never_collides_with_v1) {
    CHECK(kt::paths::app_dir().ends_with(L"\\KCD2Trainer-V2"));
}
