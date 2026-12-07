// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
//
// A modular C++ framework for real-time and offline audio/DSP processing.
// GRAFITE is designed as a flexible foundation for building modular,
// reusable, and interoperable audio applications and processing components.
//
// Copyright (c) 2026 GRAFITE contributors.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//
// This file is part of GRAFITE and is distributed under the terms of the
// GNU Lesser General Public License. See the LICENSE file for details.
// =============================================================================

#include "../support/check.hpp"

#include <stdexcept>

#include "loopback_config.hpp"

using grafite::examples::LoopbackConfig;

template <typename F>
void rejects(F action)
{
    bool rejected = false;
    try {
        action();
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
}

int main()
{
    LoopbackConfig config;
    config.validate(false);
    config.validate(true);
    GRAFITE_CHECK(config.input_rate == 48000 && config.output_rate == 48000);
    GRAFITE_CHECK(config.block_size == 512 && config.fifo_target == 9600);
    GRAFITE_CHECK(config.fifo_capacity == 48000);

    // Check parsing without hiding side effects inside assert().
    const bool output = config.set_option("--output-rate", "44100");
    const bool block = config.set_option("--block-size", "256");
    const bool target = config.set_option("--fifo-target", "2400");
    const bool capacity = config.set_option("--fifo-capacity", "12000");
    const bool unknown = config.set_option("--duration", "30");
    GRAFITE_CHECK(output && block && target && capacity && !unknown);
    GRAFITE_CHECK(config.output_rate == 44100 && config.block_size == 256);
    GRAFITE_CHECK(config.fifo_target == 2400 && config.fifo_capacity == 12000);
    config.validate(true);

    rejects([&] { config.set_option("--input-rate", "-1"); });
    rejects([&] { config.set_option("--output-rate", "48000Hz"); });
    rejects([&] { config.set_option("--block-size", "0"); });
    rejects([&] { config.set_option("--fifo-capacity", "999999999999"); });

    auto invalid = config;
    invalid.fifo_target = invalid.fifo_capacity;
    rejects([&] { invalid.validate(false); });
    invalid = config;
    invalid.fifo_capacity = invalid.fifo_target + invalid.block_size - 1;
    rejects([&] { invalid.validate(false); });
    invalid = config;
    invalid.fifo_target = 4U * invalid.input_rate + 1;
    invalid.fifo_capacity = invalid.fifo_target + invalid.block_size;
    rejects([&] { invalid.validate(false); });
    invalid = config;
    invalid.input_rate = 128000;
    invalid.output_rate = 8000;
    invalid.validate(false);
    rejects([&] { invalid.validate(true); });
    invalid.input_rate = 192000;
    rejects([&] { invalid.validate(false); });

    return 0;
}
