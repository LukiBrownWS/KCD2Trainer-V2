#include "loader/loader_paths.hpp"
#include "test.hpp"

TEST(loader_window_class_is_distinct_from_v1) {
    CHECK(kt::loader::window_class_base().rfind(L"KCD2TrainerV2Loader", 0) == 0);
    CHECK(kt::loader::window_class_base() != L"KCD2TrainerLoader");
}

TEST(loader_app_dir_is_scoped_to_v2) {
    CHECK(kt::loader::app_dir().ends_with(L"\\KCD2Trainer-V2"));
}
