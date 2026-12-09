// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file harness.hpp
 * @brief Minimal Catch2-compatible TEST_CASE / REQUIRE for host unit tests.
 *
 * Runner is CTest (`add_test`); macros mimic Catch2 so CLion can discover cases.
 * Not a full Catch2 dependency.
 */

#pragma once

#include <stdexcept>
#include <string>
#include <vector>

namespace unit_test {

struct TestCase {
    const char* name;
    void (*fn)();
};

[[nodiscard]] std::vector<TestCase>& registry();

struct Registrar {
    Registrar(const char* name, void (*fn)()) {
        registry().push_back(TestCase{name, fn});
    }
};

struct RequireFailed : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/**
 * Runs the registered suite (plain text, Catch2-like XML, or --list-tests).
 * @param suite_name Name embedded in XML output (e.g. "modbus_tests").
 */
[[nodiscard]] int run(int argc, char** argv, const char* suite_name);

} // namespace unit_test

#define UNIT_TEST_CONCAT_INNER(a, b) a##b
#define UNIT_TEST_CONCAT(a, b)       UNIT_TEST_CONCAT_INNER(a, b)

#define TEST_CASE(name, tags)                                                                                          \
    static void UNIT_TEST_CONCAT(test_fn_, __LINE__)();                                                                \
    static ::unit_test::Registrar UNIT_TEST_CONCAT(registrar_, __LINE__)(name, &UNIT_TEST_CONCAT(test_fn_, __LINE__)); \
    static void UNIT_TEST_CONCAT(test_fn_, __LINE__)()

#define REQUIRE(expr)                                                                                                  \
    do {                                                                                                               \
        if (!(expr)) {                                                                                                 \
            throw ::unit_test::RequireFailed(std::string("REQUIRE failed: ") + #expr + " (" + __FILE__ + ":" +         \
                                             std::to_string(__LINE__) + ")");                                          \
        }                                                                                                              \
    } while (0)
