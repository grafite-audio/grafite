// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace grafite::test {

[[noreturn]] inline void fail(const char* file, int line,
                              const char* expression,
                              const char* message = nullptr) noexcept
{
    std::fprintf(stderr, "%s:%d: GRAFITE_CHECK failed: %s\n",
                 file, line, expression);
    if (message) {
        std::fprintf(stderr, "%s\n", message);
    }
    std::fflush(stderr);
    std::exit(EXIT_FAILURE);
}

inline void check_message(const char* file, int line, const char* expression,
                          bool condition, const char* message) noexcept
{
    if (!condition) {
        fail(file, line, expression, message);
    }
}

// Absolute tolerance. Convert before subtracting (including integer inputs).
// Nonfinite values and negative or nonfinite tolerances are failures.
inline void check_near(const char* file, int line, const char* expression,
                       long double actual, long double expected,
                       long double tolerance) noexcept
{
    if (!std::isfinite(actual) || !std::isfinite(expected) ||
        !std::isfinite(tolerance) || tolerance < 0 ||
        std::abs(actual - expected) > tolerance) {
        std::fprintf(stderr, "actual=%.18Lg expected=%.18Lg tolerance=%.18Lg\n",
                     actual, expected, tolerance);
        fail(file, line, expression);
    }
}

} // namespace grafite::test

// Variadic spelling preserves expressions containing template/braced commas.
// Each expression is evaluated once, regardless of NDEBUG. The relative
// evaluation order of separate function arguments is unspecified.
#define GRAFITE_CHECK(...)                                                    \
    do {                                                                      \
        if (!static_cast<bool>((__VA_ARGS__))) {                               \
            ::grafite::test::fail(__FILE__, __LINE__, #__VA_ARGS__);             \
        }                                                                     \
    } while (false)

#define GRAFITE_CHECK_MSG(...)                                                \
    ::grafite::test::check_message(__FILE__, __LINE__, #__VA_ARGS__, __VA_ARGS__)

#define GRAFITE_CHECK_NEAR(...)                                               \
    ::grafite::test::check_near(__FILE__, __LINE__, #__VA_ARGS__, __VA_ARGS__)
