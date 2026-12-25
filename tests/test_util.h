// Assertions for Result<T> and Status.
#ifndef SQLIXX_TESTS_TEST_UTIL_H_
#define SQLIXX_TESTS_TEST_UTIL_H_

#include <utility>

#include <gtest/gtest.h>

#include "sqlixx/result.h"

#define SQLIXX_CONCAT_INNER(a, b) a##b
#define SQLIXX_CONCAT(a, b) SQLIXX_CONCAT_INNER(a, b)

// Fails the test with the error message unless `expr` succeeded.
#define ASSERT_OK(expr)                                                       \
    do {                                                                      \
        const auto& sqlixx_status_ = (expr);                                  \
        ASSERT_TRUE(sqlixx_status_.ok()) << sqlixx_status_.error().message(); \
    } while (false)

#define EXPECT_OK(expr)                                                       \
    do {                                                                      \
        const auto& sqlixx_status_ = (expr);                                  \
        EXPECT_TRUE(sqlixx_status_.ok()) << sqlixx_status_.error().message(); \
    } while (false)

// Evaluates `expr`, fails the test on an error, and moves the value into `lhs`.
#define ASSERT_OK_AND_ASSIGN(lhs, expr) \
    SQLIXX_ASSERT_OK_AND_ASSIGN_IMPL(SQLIXX_CONCAT(sqlixx_result_, __LINE__), lhs, expr)
#define SQLIXX_ASSERT_OK_AND_ASSIGN_IMPL(result, lhs, expr) \
    auto result = (expr);                                   \
    ASSERT_TRUE(result.ok()) << result.error().message();   \
    lhs = std::move(result).value()

// Expects `expr` to fail with the given StatusCode.
#define EXPECT_ERROR_CODE(expr, expected_code)                    \
    do {                                                          \
        const auto& sqlixx_status_ = (expr);                      \
        ASSERT_FALSE(sqlixx_status_.ok()) << "expected an error"; \
        EXPECT_EQ(sqlixx_status_.error().code(), (expected_code)) \
            << sqlixx_status_.error().message();                  \
    } while (false)

#endif  // SQLIXX_TESTS_TEST_UTIL_H_
