cmake_minimum_required(VERSION 3.14)
project(schedule_bot CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(CURL REQUIRED)
find_package(nlohmann_json REQUIRED)

add_library(schedule_logger STATIC
  Logging/logger.cpp
)
target_include_directories(schedule_logger PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(schedule_logic STATIC
  schedule_logic.cpp
)
target_include_directories(schedule_logic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(schedule_logic PUBLIC nlohmann_json::nlohmann_json schedule_logger)

add_executable(schedule_bot
  main.cpp
  telegram_client.cpp
)
target_link_libraries(schedule_bot PRIVATE schedule_logic schedule_logger CURL::libcurl)

enable_testing()
find_package(GTest QUIET)
if(NOT GTest_FOUND)
  include(FetchContent)
  FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
endif()

add_executable(schedule_logic_test
  schedule_logic_test.cpp
)
target_link_libraries(schedule_logic_test
  PRIVATE
    schedule_logic
    schedule_logger
    GTest::gtest
    GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(schedule_logic_test)

find_package(Threads REQUIRED)
add_library(schedule_rate_limiter STATIC rate_limiter.cpp)
target_include_directories(schedule_rate_limiter PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(schedule_rate_limiter PUBLIC Threads::Threads)

add_executable(rate_limiter_test rate_limiter_test.cpp)
target_link_libraries(rate_limiter_test PRIVATE schedule_rate_limiter GTest::gtest GTest::gtest_main)
gtest_discover_tests(rate_limiter_test)

add_library(schedule_notifier STATIC notifier.cpp)
target_include_directories(schedule_notifier PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(schedule_notifier PUBLIC schedule_logic schedule_logger nlohmann_json::nlohmann_json Threads::Threads)

add_executable(notifier_test notifier_test.cpp)
target_link_libraries(notifier_test PRIVATE schedule_notifier GTest::gtest GTest::gtest_main)
gtest_discover_tests(notifier_test)
# Тесты логирования на Catch2 (см. Logging/CMakeLists.txt).
add_subdirectory(Logging)
