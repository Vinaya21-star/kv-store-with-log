cmake_minimum_required(VERSION 3.20)
project(kv_store_with_log CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra -Wpedantic)

option(ASAN "Address and undefined behaviour checks" OFF)
if(ASAN)
  add_compile_options(-fsanitize=address,undefined -g)
  add_link_options(-fsanitize=address,undefined)
endif()

include(FetchContent)
FetchContent_Declare(googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.14.0
  GIT_SHALLOW ON)
FetchContent_MakeAvailable(googletest)

enable_testing()
include(GoogleTest)

add_library(kvstore
  src/crc32.cpp
  src/kv_store.cpp
  src/record.cpp)
target_include_directories(kvstore PUBLIC include)

add_executable(kv src/main.cpp)
target_link_libraries(kv PRIVATE kvstore)

add_executable(benchmark bench/benchmark.cpp)
target_link_libraries(benchmark PRIVATE kvstore)

add_executable(tests
  tests/compaction_test.cpp
  tests/crc32_test.cpp
  tests/failure_test.cpp
  tests/fault_injection.cpp
  tests/kill_test.cpp
  tests/kv_store_test.cpp
  tests/lock_test.cpp
  tests/random_test.cpp
  tests/record_test.cpp
  tests/recovery_test.cpp
  tests/sync_test.cpp
  tests/test_util_test.cpp)
target_link_libraries(tests PRIVATE kvstore GTest::gtest_main)
# Sends these system calls to the __wrap_ functions in tests/fault_injection.cpp.
target_link_options(tests PRIVATE LINKER:--wrap=fsync,--wrap=ftruncate,--wrap=rename,--wrap=write)
gtest_discover_tests(tests)
add_test(NAME Cli COMMAND ${CMAKE_SOURCE_DIR}/tests/cli_test.sh $<TARGET_FILE:kv>)
