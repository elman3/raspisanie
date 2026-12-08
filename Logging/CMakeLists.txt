find_package(Catch2 3 QUIET)
if(NOT Catch2_FOUND)
  include(FetchContent)
  FetchContent_Declare(
    Catch2
    URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.7.1.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_MakeAvailable(Catch2)
  list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
endif()
include(Catch)

add_executable(logger_test logger_test.cpp)
target_link_libraries(logger_test PRIVATE schedule_logger Catch2::Catch2WithMain)
catch_discover_tests(logger_test)

add_executable(logger_system_test logger_system_test.cpp)
target_compile_definitions(logger_system_test
  PRIVATE SCHEDULE_BOT_EXE="$<TARGET_FILE:schedule_bot>")
target_link_libraries(logger_system_test PRIVATE Catch2::Catch2WithMain)
add_dependencies(logger_system_test schedule_bot)
catch_discover_tests(logger_system_test)