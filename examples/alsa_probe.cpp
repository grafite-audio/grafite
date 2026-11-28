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
// ===========================================================================

#include "alsa_backend.hpp"

#include <charconv>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

using namespace grafite::io::alsa;

template <typename T>
T parse_positive(std::string_view value)
{
    T result{};
    const auto [end, error] = std::from_chars(
        value.data(), value.data() + value.size(), result
    );
    if (error != std::errc{} || end != value.data() + value.size() ||
        result == 0) {
        throw std::invalid_argument("Expected a positive integer");
    }
    return result;
}

void print_config(const char* label, const PcmConfig& config)
{
    std::cout << label << ": " << config.device << '\n'
              << "  direction: "
              << (config.direction == Direction::playback ?
                  "playback" : "capture") << '\n'
              << "  format: "
              << (config.format == Format::float32 ? "Float32" : "S16")
              << " (native endian, interleaved)\n"
              << "  rate: " << config.sample_rate << " Hz\n"
              << "  channels: " << config.channels << '\n'
              << "  period: " << config.period_frames << " frames\n"
              << "  buffer: " << config.buffer_frames << " frames\n";
}

}  // namespace

int main(int argc, char* argv[])
{
    try {
        if (argc == 1 || (argc == 2 &&
                         std::string_view(argv[1]) == "--list")) {
            for (const auto& device : discover_devices()) {
                std::cout << device.name << " ["
                          << (device.playback ? "playback " : "")
                          << (device.capture ? "capture" : "") << "]\n"
                          << "  " << device.description << '\n';
            }
            return 0;
        }
        const std::string_view direction(argv[1]);
        if (argc > 8 ||
            (direction != "playback" && direction != "capture")) {
            std::cerr << "Usage: " << argv[0] << " --list\n"
                      << "       " << argv[0]
                      << " playback|capture [device [rate [channels"
                      << " [period [buffer [float32|s16]]]]]]\n";
            return 2;
        }
        PcmConfig config;
        config.direction = direction == "playback" ?
            Direction::playback : Direction::capture;
        config.channels = config.direction == Direction::playback ? 2 : 1;
        if (argc > 2) config.device = argv[2];
        if (argc > 3) config.sample_rate = parse_positive<unsigned>(argv[3]);
        if (argc > 4) config.channels = parse_positive<unsigned>(argv[4]);
        if (argc > 5) {
            config.period_frames = parse_positive<snd_pcm_uframes_t>(argv[5]);
        }
        if (argc > 6) {
            config.buffer_frames = parse_positive<snd_pcm_uframes_t>(argv[6]);
        }
        if (argc > 7) {
            const std::string_view format(argv[7]);
            if (format != "float32" && format != "s16") {
                throw std::invalid_argument("Expected float32 or s16");
            }
            config.format = format == "float32" ?
                Format::float32 : Format::signed16;
        }
        print_config("Requested PCM", config);
        AlsaPcm pcm(config);
        print_config("Applied PCM", pcm.config());
        std::cout << "Configuration successful; no audio transferred.\n";
    } catch (const std::exception& error) {
        std::cerr << "ALSA probe failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
