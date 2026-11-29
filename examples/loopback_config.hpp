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

#ifndef GRAFITE_EXAMPLES_LOOPBACK_CONFIG_HPP
#define GRAFITE_EXAMPLES_LOOPBACK_CONFIG_HPP

#include <charconv>
#include <stdexcept>
#include <string>
#include <string_view>

#include "grafite/core/types.hpp"

namespace grafite::examples {

/// Example-only CLI limits, not limits on the library or audio hardware.
inline unsigned parse_loopback_unsigned(
    std::string_view option, std::string_view value,
    unsigned minimum, unsigned maximum
)
{
    unsigned result = 0;
    const auto [end, error] = std::from_chars(
        value.data(), value.data() + value.size(), result
    );
    if (error != std::errc{} || end != value.data() + value.size() ||
        result < minimum || result > maximum) {
        throw std::invalid_argument(
            std::string(option) + " must be an integer in [" +
            std::to_string(minimum) + ", " + std::to_string(maximum) + "]"
        );
    }
    return result;
}

/// Frame counts for FIFO settings are in the input stream's clock domain.
struct LoopbackConfig {
    unsigned input_rate = 48000;
    unsigned output_rate = 48000;
    FrameCount block_size = 512;
    FrameCount fifo_target = 9600;
    FrameCount fifo_capacity = 48000;

    /// Returns false for options owned by the calling example.
    bool set_option(std::string_view option, std::string_view value)
    {
        if (option == "--input-rate") {
            input_rate = parse_loopback_unsigned(option, value, 8000, 192000);
        } else if (option == "--output-rate") {
            output_rate = parse_loopback_unsigned(option, value, 8000, 192000);
        } else if (option == "--block-size") {
            block_size = parse_loopback_unsigned(option, value, 1, 8192);
        } else if (option == "--fifo-target") {
            fifo_target = parse_loopback_unsigned(option, value, 2, 1920000);
        } else if (option == "--fifo-capacity") {
            fifo_capacity = parse_loopback_unsigned(option, value, 2, 1920000);
        } else {
            return false;
        }
        return true;
    }

    /// Reject impossible configurations before allocating/opening devices.
    /// These checks do not guarantee glitch-free operation.
    void validate(bool adaptive) const
    {
        if (input_rate < 8000 || input_rate > 192000 ||
            output_rate < 8000 || output_rate > 192000 ||
            block_size == 0 || block_size > 8192 ||
            fifo_capacity > 1920000 || fifo_target < 2 ||
            fifo_target >= fifo_capacity ||
            fifo_capacity - fifo_target < block_size) {
            throw std::invalid_argument(
                "Invalid loopback configuration: FIFO must have at least "
                "one block of free space above its target"
            );
        }
        // Keep priming within the ALSA example's five-second timeout
        // with nominal margin for scheduling.
        if (fifo_target > 4U * input_rate) {
            throw std::invalid_argument("FIFO target exceeds four seconds");
        }
        const double ratio = static_cast<double>(input_rate) / output_rate;
        if (ratio * (adaptive ? 1.0003 : 1.0) > 16.0) {
            throw std::invalid_argument("SRC ratio exceeds supported range");
        }
    }
};

inline constexpr const char* loopback_config_help =
    " [--input-rate Hz] [--output-rate Hz] [--block-size frames]"
    " [--fifo-target frames] [--fifo-capacity frames]";

}  // namespace grafite::examples

#endif  // GRAFITE_EXAMPLES_LOOPBACK_CONFIG_HPP
