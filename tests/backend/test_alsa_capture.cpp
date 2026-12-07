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

#include "alsa_capture.hpp"

#include <cmath>
#include <stdexcept>

namespace {

using namespace grafite;
using namespace grafite::io::alsa;

PcmConfig null_config()
{
    PcmConfig config;
    config.device = "null";
    config.direction = Direction::capture;
    config.channels = 2;
    config.period_frames = 128;
    config.buffer_frames = 512;
    return config;
}

class CountingSink final : public io::AudioInputSink {
public:
    void process_input(
        ConstAudioBufferView input, FrameCount frames
    ) noexcept override
    {
        GRAFITE_CHECK(input.channels() == 2);
        GRAFITE_CHECK(input.frames() == frames);
        GRAFITE_CHECK(frames > 0 && frames <= 64);
        GRAFITE_CHECK(input.channel_stride() == 64);
        for (ChannelCount ch = 0; ch < input.channels(); ++ch) {
            for (FrameCount i = 0; i < frames; ++i) {
                GRAFITE_CHECK(std::isfinite(input(ch, i)));
            }
        }
        ++calls;
        total += frames;
    }

    std::uint64_t calls = 0;
    std::uint64_t total = 0;
};

void test_complete()
{
    CountingSink sink;
    constexpr std::uint64_t frames = 1003;
    AlsaCapture capture(null_config(), sink, 64, frames);
    const auto spec = capture.stream_spec();
    GRAFITE_CHECK(spec.valid() && spec.sample_rate == 48000.0);
    GRAFITE_CHECK(spec.channels == 2 && spec.max_block_size == 64);
    capture.start();
    capture.wait();
    const auto d = capture.diagnostics();
    GRAFITE_CHECK(d.requested_frames == frames);
    GRAFITE_CHECK(d.captured_frames == frames && d.delivered_frames == frames);
    GRAFITE_CHECK(sink.total == frames && sink.calls >= 16);
    GRAFITE_CHECK(d.read_calls >= sink.calls);
    GRAFITE_CHECK(d.error == 0 && d.cleanup_error == 0);
    GRAFITE_CHECK(d.xruns == 0 && d.recoveries == 0 && !d.cancelled);
    bool rejected = false;
    try {
        capture.start();
    } catch (const std::logic_error&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
    capture.stop();
}

void test_cancel()
{
    CountingSink sink;
    AlsaCapture capture(null_config(), sink, 64, 4096);
    capture.start();
    capture.stop();
    capture.stop();
    const auto d = capture.diagnostics();
    GRAFITE_CHECK(d.error == 0 && d.cleanup_error == 0);
    GRAFITE_CHECK(d.captured_frames == d.delivered_frames);
    GRAFITE_CHECK(d.delivered_frames == sink.total);
    GRAFITE_CHECK(d.captured_frames <= d.requested_frames);
    GRAFITE_CHECK(d.cancelled || d.captured_frames == d.requested_frames);
}

void test_invalid_config()
{
    CountingSink sink;
    auto config = null_config();
    config.direction = Direction::playback;
    bool rejected = false;
    try {
        AlsaCapture capture(config, sink, 64, 1003);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
    rejected = false;
    try {
        AlsaCapture capture(null_config(), sink, 0, 1003);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
}

}  // namespace

int main()
{
    test_complete();
    test_cancel();
    test_invalid_config();
    return 0;
}
