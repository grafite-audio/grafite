// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../examples/multi_client/clock_observation.hpp"

#include <optional>
#include <string>

int main()
{
    using multi_client::observe_anchor;
    using Frame = std::optional<std::uint64_t>;
    unsigned reads = 0, pauses = 0;
    const auto pause = [&] { ++pauses; };
    GRAFITE_CHECK(observe_anchor([&] {
        ++reads;
        return Frame{0};
    }, pause) == 0);
    GRAFITE_CHECK(reads == 1 && pauses == 0);

    reads = pauses = 0;
    GRAFITE_CHECK(observe_anchor([&]() -> Frame {
        if (++reads < 3) return std::nullopt;
        return 512;
    }, pause) == 512);
    GRAFITE_CHECK(reads == 3 && pauses == 2);

    reads = pauses = 0;
    bool exhausted = false;
    try {
        (void)observe_anchor([&]() -> Frame {
            ++reads;
            return std::nullopt;
        }, pause);
    } catch (const std::runtime_error& e) {
        exhausted = std::string(e.what()) == "processing clock anchor unavailable";
    }
    GRAFITE_CHECK(exhausted && reads == 4 && pauses == 3);

    reads = pauses = 0;
    bool failed = false;
    try {
        (void)observe_anchor([&]() -> Frame {
            if (++reads == 1) return std::nullopt;
            throw std::runtime_error("transport or invalid status");
        }, pause);
    } catch (const std::runtime_error& e) {
        failed = std::string(e.what()) == "transport or invalid status";
    }
    GRAFITE_CHECK(failed && reads == 2 && pauses == 1);
}
