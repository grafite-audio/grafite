// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "check.hpp"

#include <limits>
#include <string_view>

int main(int argc, char** argv)
{
    const std::string_view mode = argc > 1 ? argv[1] : "--normal";
    if (mode == "--fail-check") {
        GRAFITE_CHECK(false);
    } else if (mode == "--fail-message") {
        GRAFITE_CHECK_MSG(false, "negative message probe");
    } else if (mode == "--fail-near") {
        GRAFITE_CHECK_NEAR(1.0, 2.0, 0.1);
    } else if (mode == "--fail-nan") {
        GRAFITE_CHECK_NEAR(std::numeric_limits<double>::quiet_NaN(), 1, 0);
    } else if (mode == "--fail-inf") {
        const auto inf = std::numeric_limits<double>::infinity();
        GRAFITE_CHECK_NEAR(inf, inf, 0);
    } else if (mode == "--fail-tolerance") {
        GRAFITE_CHECK_NEAR(1, 1, -1);
    } else if (mode == "--fail-infinite-tolerance") {
        GRAFITE_CHECK_NEAR(1, 1, std::numeric_limits<double>::infinity());
    } else if (mode == "--fail-nan-tolerance") {
        GRAFITE_CHECK_NEAR(1, 1, std::numeric_limits<double>::quiet_NaN());
    } else if (mode == "--expect-ndebug") {
#ifndef NDEBUG
        GRAFITE_CHECK_MSG(false, "Release build must define NDEBUG");
#endif
    } else if (mode != "--normal") {
        return 2;
    }

    int count = 0;
    GRAFITE_CHECK(++count == 1);
    GRAFITE_CHECK(count == 1);

    int message_count = 0;
    GRAFITE_CHECK_MSG(++message_count == 1, "single evaluation");
    GRAFITE_CHECK(message_count == 1);

    int a = 0, b = 0, t = 0;
    GRAFITE_CHECK_NEAR(++a, ++b, ++t);
    GRAFITE_CHECK(a == 1 && b == 1 && t == 1);
    GRAFITE_CHECK_NEAR(1.0, 1.25, 0.25);
    GRAFITE_CHECK_NEAR(1, 1, 0);
    return 0;
}
