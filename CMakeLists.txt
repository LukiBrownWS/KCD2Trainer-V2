cmake_minimum_required(VERSION 3.20)
project(KCD2TrainerV2 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(KT_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

# ---------------- portable core (unit tested natively) ----------------
set(KT_V2_PORTABLE_SOURCES
  src/core/log.cpp
  src/core/paths.cpp
  src/engine/pe_image.cpp
  src/engine/pattern.cpp
  src/engine/rtti.cpp
  src/engine/genv.cpp
  src/injector/install_check.cpp
)
if(WIN32)
  list(APPEND KT_V2_PORTABLE_SOURCES src/engine/memory_win.cpp)
endif()
add_library(kt_v2_portable STATIC ${KT_V2_PORTABLE_SOURCES})
target_include_directories(kt_v2_portable PUBLIC src)

# ---------------- native unit tests ----------------
file(GLOB KT_V2_NATIVE_TESTS tests/native/test_*.cpp)
add_executable(kt_v2_native_tests tests/native/main.cpp ${KT_V2_NATIVE_TESTS})
target_link_libraries(kt_v2_native_tests PRIVATE kt_v2_portable)
target_include_directories(kt_v2_native_tests PRIVATE tests/native)
if(WIN32)
  target_compile_definitions(kt_v2_native_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(kt_v2_native_tests PRIVATE shell32 ole32)
endif()
