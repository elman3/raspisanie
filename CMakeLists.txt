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

add_executable(logger_test Logging/logger_test.cpp)
target_link_libraries(logger_test
  PRIVATE
    schedule_logger
    GTest::gtest
    GTest::gtest_main
)
gtest_discover_tests(logger_test)

add_executable(logger_system_test Logging/logger_system_test.cpp)
target_compile_definitions(logger_system_test
  PRIVATE SCHEDULE_BOT_EXE="$<TARGET_FILE:schedule_bot>")
target_link_libraries(logger_system_test
  PRIVATE
    GTest::gtest
    GTest::gtest_main
)
add_dependencies(logger_system_test schedule_bot)
gtest_discover_tests(logger_system_test)
