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
#include "grafite/io/ring_buffer_input_sink.hpp"

#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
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
    explicit CountingSink(ChannelCount channels = 2) : channels_(channels) {}

    void process_input(
        ConstAudioBufferView input, FrameCount frames
    ) noexcept override
    {
        GRAFITE_CHECK(input.channels() == channels_);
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
private:
    const ChannelCount channels_;
};

void test_complete()
{
    CountingSink sink;
    constexpr std::uint64_t frames = 1003;
    AlsaCapture capture(null_config(), sink, 64, frames);
    const auto spec = capture.stream_spec();
    GRAFITE_CHECK(spec.valid() && spec.sample_rate == 48000.0);
    GRAFITE_CHECK(spec.channels == 2 && spec.max_block_size == 64);
    GRAFITE_CHECK(!capture.transfer_finished() && capture.delivered_frames() == 0);
    capture.start();
    capture.wait();
    const auto d = capture.diagnostics();
    GRAFITE_CHECK(d.requested_frames == frames && !d.continuous);
    GRAFITE_CHECK(capture.transfer_finished() &&
                  capture.delivered_frames() == frames);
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

void test_continuous()
{
    auto config = null_config();
    config.channels = 1;
    CountingSink sink(1);
    AlsaCapture capture(config, sink, 64, std::nullopt);
    GRAFITE_CHECK(capture.stream_spec().channels == 1);
    GRAFITE_CHECK(!capture.transfer_finished() && capture.delivered_frames() == 0);
    capture.start();
    constexpr std::uint64_t target = 2048;
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(2);
    std::uint64_t previous = 0;
    while (!capture.transfer_finished() &&
           std::chrono::steady_clock::now() < deadline) {
        const auto progress = capture.delivered_frames();
        GRAFITE_CHECK(progress >= previous);
        previous = progress;
        if (progress >= target) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const bool running = !capture.transfer_finished();
    capture.stop();
    const auto d = capture.diagnostics();
    GRAFITE_CHECK(running && previous >= target && capture.transfer_finished());
    GRAFITE_CHECK(d.continuous && d.requested_frames == 0 && d.cancelled);
    GRAFITE_CHECK(d.captured_frames >= previous &&
                  d.captured_frames == d.delivered_frames &&
                  d.delivered_frames == capture.delivered_frames() &&
                  d.delivered_frames == sink.total);
    GRAFITE_CHECK(sink.calls > 0 && d.read_calls >= sink.calls);
    GRAFITE_CHECK(!d.error && !d.cleanup_error && !d.xruns && !d.recoveries);
    capture.stop();
    capture.wait();
    GRAFITE_CHECK(capture.delivered_frames() == d.delivered_frames &&
                  sink.total == d.delivered_frames);
    bool rejected = false;
    try {
        capture.start();
    } catch (const std::logic_error&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
    std::cout << "alsa_continuous_capture_frames=" << d.delivered_frames
              << " cancelled=" << d.cancelled << " xruns=" << d.xruns << '\n';
}

void test_fifo_delivery()
{
    auto config = null_config();
    config.channels = 1;
    io::AudioRingBuffer ring(1, 128);
    io::RingBufferInputSink sink(ring);
    AlsaCapture capture(config, sink, 64, 131);
    capture.start();
    capture.wait();
    const auto d = capture.diagnostics();
    const auto b = sink.diagnostics();
    GRAFITE_CHECK(!d.continuous && !d.cancelled && !d.error && !d.cleanup_error);
    GRAFITE_CHECK(d.captured_frames == 131 && d.delivered_frames == 131 &&
                  b.received_frames == 131 && b.written_frames == 128 &&
                  b.dropped_frames == 3 && b.overflow_events > 0 &&
                  b.invalid_blocks == 0);
    AudioBuffer output(1, 128);
    GRAFITE_CHECK(ring.read(output.view(), 128) == 128);
    for (FrameCount i = 0; i < 128; ++i)
        GRAFITE_CHECK(output(0, i) == 0.0F);
    GRAFITE_CHECK(ring.available_read() == 0);
    std::cout << "alsa_capture_fifo_received=" << b.received_frames
              << " written=" << b.written_frames
              << " dropped=" << b.dropped_frames << '\n';
}

void test_stop_before_start()
{
    CountingSink sink;
    AlsaCapture capture(null_config(), sink, 64, std::nullopt);
    capture.stop();
    capture.stop();
    GRAFITE_CHECK(!capture.transfer_finished() && capture.delivered_frames() == 0);
    bool rejected = false;
    try {
        capture.start();
    } catch (const std::logic_error&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected && sink.total == 0);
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
    rejected = false;
    try {
        AlsaCapture capture(null_config(), sink, 64, std::uint64_t{0});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
    rejected = false;
    try {
        AlsaCapture capture(null_config(), sink, 0, std::nullopt);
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
    test_continuous();
    test_stop_before_start();
    test_fifo_delivery();
    return 0;
}
