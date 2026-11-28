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

#include "alsa_capture.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

class LevelMeter final : public grafite::io::AudioInputSink {
public:
    void process_input(
        grafite::ConstAudioBufferView input,
        grafite::FrameCount frames
    ) noexcept override
    {
        frames_ += frames;
        for (grafite::ChannelCount ch = 0; ch < input.channels(); ++ch) {
            for (grafite::FrameCount i = 0; i < frames; ++i) {
                const double sample = input(ch, i);
                if (std::isfinite(sample)) {
                    energy_ += sample * sample;
                    peak_ = std::max(peak_, std::abs(sample));
                    ++samples_;
                } else {
                    ++nonfinite_;
                }
            }
        }
    }

    std::uint64_t frames_ = 0;
    std::uint64_t samples_ = 0;
    std::uint64_t nonfinite_ = 0;
    double energy_ = 0.0;
    double peak_ = 0.0;
};

unsigned parse_duration(std::string_view value)
{
    unsigned seconds = 0;
    const auto [end, error] = std::from_chars(
        value.data(), value.data() + value.size(), seconds
    );
    if (error != std::errc{} || end != value.data() + value.size() ||
        seconds == 0 || seconds > 3600) {
        throw std::invalid_argument("Duration must be 1..3600 seconds");
    }
    return seconds;
}

}  // namespace

int main(int argc, char* argv[])
{
    using namespace grafite::io::alsa;
    try {
        if (argc > 3 || (argc == 2 &&
                         std::string_view(argv[1]) == "--help")) {
            std::cout << "Usage: " << argv[0]
                      << " [PCM device [seconds]]\n";
            return argc > 3 ? 2 : 0;
        }
        PcmConfig config;
        config.direction = Direction::capture;
        config.channels = 1;
        if (argc > 1) {
            config.device = argv[1];
        }
        const unsigned seconds = argc > 2 ? parse_duration(argv[2]) : 5;
        const auto frames = static_cast<std::uint64_t>(seconds) *
                            config.sample_rate;
        LevelMeter meter;
        AlsaCapture capture(config, meter, 512, frames);
        const auto& actual = capture.config();
        std::cout << "PCM device: " << actual.device
                  << "\nSample rate: " << actual.sample_rate
                  << "\nChannels: " << actual.channels
                  << "\nPeriod frames: " << actual.period_frames
                  << "\nBuffer frames: " << actual.buffer_frames
                  << "\nCapturing microphone for " << seconds
                  << " seconds..." << std::endl;
        capture.start();
        capture.wait();

        const auto d = capture.diagnostics();
        const double rms = meter.samples_ == 0 ? 0.0 :
            std::sqrt(meter.energy_ / static_cast<double>(meter.samples_));
        std::cout << "Requested frames: " << d.requested_frames
                  << "\nCaptured frames: " << d.captured_frames
                  << "\nDelivered frames: " << d.delivered_frames
                  << "\nMeter frames: " << meter.frames_
                  << "\nRead calls: " << d.read_calls
                  << "\nPartial reads: " << d.partial_reads
                  << "\nWait timeouts: " << d.wait_timeouts
                  << "\nXRUN events: " << d.xruns
                  << "\nRecovery events: " << d.recoveries
                  << "\nPCM error: " << d.error
                  << "\nCleanup error: " << d.cleanup_error
                  << "\nCancelled: " << std::boolalpha << d.cancelled
                  << "\nInput level samples: " << meter.samples_
                  << "\nInput nonfinite samples: " << meter.nonfinite_
                  << "\nRMS: " << rms
                  << "\nPeak: " << meter.peak_ << '\n';
        if (d.error != 0) {
            std::cerr << "ALSA capture transfer failed: "
                      << snd_strerror(d.error) << '\n';
        }
        // Silence is valid (e.g. the null PCM); listening tests must
        // independently confirm nonzero levels on an actual microphone.
        return d.error == 0 && d.cleanup_error == 0 && !d.cancelled &&
               d.requested_frames == d.captured_frames &&
               d.captured_frames == d.delivered_frames &&
               d.delivered_frames == meter.frames_ &&
               meter.nonfinite_ == 0 &&
               meter.samples_ == meter.frames_ * actual.channels ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "ALSA capture failed: " << error.what() << '\n';
        return 1;
    }
}
