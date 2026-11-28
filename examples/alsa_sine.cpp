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

#include "alsa_playback.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

int main(int argc, char* argv[])
{
    using namespace grafite::io::alsa;
    try {
        if (argc > 2 || (argc == 2 &&
                         std::string_view(argv[1]) == "--help")) {
            std::cout << "Usage: " << argv[0] << " [PCM device]\n";
            return argc > 2 ? 2 : 0;
        }

        PcmConfig config;
        if (argc == 2) {
            config.device = argv[1];
        }
        constexpr unsigned seconds = 3;
        constexpr double pi = 3.14159265358979323846;
        constexpr double frequency = 440.0;
        constexpr double amplitude = 0.1;
        const auto frames = config.sample_rate * seconds;
        std::vector<float> samples(frames * config.channels);
        for (unsigned i = 0; i < frames; ++i) {
            // Short fade at both ends to avoid a discontinuity.
            const double fade = std::min(1.0,
                std::min(static_cast<double>(i),
                         static_cast<double>(frames - 1 - i)) /
                (0.01 * config.sample_rate));
            const auto sample = static_cast<float>(
                amplitude * fade *
                std::sin(2.0 * pi * frequency * i / config.sample_rate)
            );
            for (unsigned ch = 0; ch < config.channels; ++ch) {
                samples[i * config.channels + ch] = sample;
            }
        }

        AlsaPlayback playback(config, std::move(samples));
        const auto& actual = playback.config();
        std::cout << "PCM device: " << actual.device
                  << "\nSample rate: " << actual.sample_rate
                  << "\nChannels: " << actual.channels
                  << "\nPeriod frames: " << actual.period_frames
                  << "\nBuffer frames: " << actual.buffer_frames
                  << "\nPlaying a quiet 440 Hz sine for 3 seconds..."
                  << std::endl;
        playback.start();
        playback.wait();
        const auto d = playback.diagnostics();
        std::cout << "Requested frames: " << d.requested_frames
                  << "\nWritten frames: " << d.written_frames
                  << "\nWrite calls: " << d.write_calls
                  << "\nPartial writes: " << d.partial_writes
                  << "\nWait timeouts: " << d.wait_timeouts
                  << "\nXRUN events: " << d.xruns
                  << "\nRecovery events: " << d.recoveries
                  << "\nPCM error: " << d.error
                  << "\nCleanup error: " << d.cleanup_error
                  << "\nDrained: " << std::boolalpha << d.drained
                  << "\nCancelled: " << d.cancelled << '\n';
        if (d.error != 0) {
            std::cerr << "ALSA transfer failed: "
                      << snd_strerror(d.error) << '\n';
        }
        return d.error == 0 && d.cleanup_error == 0 && d.drained &&
               d.written_frames == d.requested_frames ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "ALSA sine failed: " << error.what() << '\n';
        return 1;
    }
}
