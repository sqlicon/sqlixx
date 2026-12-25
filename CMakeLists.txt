cmake_minimum_required(VERSION 3.24)
project(sqlixx VERSION 0.1.0 LANGUAGES C CXX)

string(COMPARE EQUAL "${CMAKE_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}" SQLIXX_IS_TOP_LEVEL)
option(SQLIXX_BUILD_TESTS "Build the sqlixx unit tests" ${SQLIXX_IS_TOP_LEVEL})
set(SQLIXX_LIBSQLI_SOURCE_DIR "" CACHE PATH
    "Use a local libsqli checkout instead of fetching the pinned revision")

include(FetchContent)
if(SQLIXX_LIBSQLI_SOURCE_DIR)
    FetchContent_Declare(libsqli SOURCE_DIR "${SQLIXX_LIBSQLI_SOURCE_DIR}")
else()
    FetchContent_Declare(libsqli
        GIT_REPOSITORY https://github.com/sqlicon/libsqli.git
        GIT_TAG 9c727ae98f16c49d66005a303703c6931fcf8303)
endif()
block()
    set(SQLI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(SQLI_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
    set(SQLI_BUILD_CLI OFF CACHE BOOL "" FORCE)
    set(SQLI_ENABLE_SANITIZERS OFF CACHE BOOL "" FORCE)
    set(SQLI_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(libsqli)
endblock()

add_library(sqlixx STATIC
    src/error.cc
    src/handles.cc
    src/native_values.cc
    src/params.cc
    src/types.cc
    src/decimal.cc
    src/temporal.cc
    src/descriptor.cc
    src/result_set.cc
    src/statement.cc
    src/session.cc
    src/pool.cc
    src/sblob.cc
    src/cancel.cc)
add_library(sqlixx::sqlixx ALIAS sqlixx)
target_include_directories(sqlixx PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_compile_features(sqlixx PUBLIC cxx_std_20)
# libsqli stays an implementation detail: the public headers never include it.
target_link_libraries(sqlixx PRIVATE sqli)
if(MSVC)
    target_compile_options(sqlixx PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(sqlixx PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()

if(SQLIXX_BUILD_TESTS)
    enable_testing()
    find_package(GTest CONFIG QUIET)
    if(NOT GTest_FOUND)
        find_package(GTest REQUIRED)
    endif()
    add_executable(sqlixx-tests
        tests/test_values.cc
        tests/test_errors.cc
        tests/test_live.cc)
    target_link_libraries(sqlixx-tests PRIVATE sqlixx GTest::gtest GTest::gtest_main)
    if(MSVC)
        target_compile_options(sqlixx-tests PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(sqlixx-tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    include(GoogleTest)
    gtest_discover_tests(sqlixx-tests DISCOVERY_MODE PRE_TEST)
endif()
