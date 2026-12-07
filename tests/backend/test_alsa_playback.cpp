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

#include "alsa_playback.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <stdexcept>
#include <vector>

namespace {

using namespace grafite::io::alsa;

PcmConfig null_config()
{
    PcmConfig config;
    config.device = "null";
    config.period_frames = 128;
    config.buffer_frames = 512;
    return config;
}

void test_complete()
{
    const auto config = null_config();
    constexpr unsigned frames = 1003;
    AlsaPlayback playback(config, std::vector<float>(frames * 2, 0.01F));
    const auto spec = playback.stream_spec();
    GRAFITE_CHECK(spec.valid() && spec.sample_rate == 48000.0);
    GRAFITE_CHECK(spec.channels == 2);
    GRAFITE_CHECK(spec.max_block_size == playback.config().period_frames);
    GRAFITE_CHECK(!playback.transfer_finished());
    playback.start();
    playback.wait();
    GRAFITE_CHECK(playback.transfer_finished());
    const auto d = playback.diagnostics();
    GRAFITE_CHECK(d.requested_frames == frames);
    GRAFITE_CHECK(d.written_frames == frames);
    GRAFITE_CHECK(d.write_calls > 0);
    GRAFITE_CHECK(d.error == 0 && d.cleanup_error == 0);
    GRAFITE_CHECK(d.xruns == 0 && d.recoveries == 0);
    GRAFITE_CHECK(d.drained && !d.cancelled);
    bool rejected = false;
    try {
        playback.start();
    } catch (const std::logic_error&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
    playback.stop();
}

void test_cancel()
{
    AlsaPlayback playback(null_config(), std::vector<float>(8192, 0.01F));
    playback.start();
    playback.stop();
    playback.stop();
    GRAFITE_CHECK(playback.transfer_finished());
    const auto d = playback.diagnostics();
    GRAFITE_CHECK(d.error == 0 && d.cleanup_error == 0);
    GRAFITE_CHECK(d.written_frames <= d.requested_frames);
    // The null device can finish before the stop request is observed.
    GRAFITE_CHECK(d.cancelled || d.drained);
}

class CountingProcessor final : public grafite::io::AudioProcessor {
public:
    void process(
        std::span<const grafite::ConstAudioBufferView> inputs,
        std::span<grafite::AudioBufferView> outputs,
        grafite::FrameCount frames
    ) noexcept override
    {
        GRAFITE_CHECK(inputs.empty() && outputs.size() == 1);
        GRAFITE_CHECK(outputs[0].channels() == 2);
        GRAFITE_CHECK(frames > 0 && frames <= 64);
        ++calls;
        total += frames;
        last = frames;
        for (grafite::ChannelCount ch = 0; ch < 2; ++ch) {
            std::fill_n(outputs[0].channel(ch), frames, 0.01F);
        }
        published.store(calls, std::memory_order_release);
    }

    std::atomic<std::uint64_t> published{0};
    std::uint64_t calls = 0;
    std::uint64_t total = 0;
    grafite::FrameCount last = 0;
};

void test_processor_playback()
{
    CountingProcessor processor;
    constexpr unsigned frames = 1003;
    AlsaPlayback playback(null_config(), processor, 64, frames);
    const auto spec = playback.stream_spec();
    GRAFITE_CHECK(spec.valid() && spec.sample_rate == 48000.0);
    GRAFITE_CHECK(spec.channels == 2 && spec.max_block_size == 64);
    playback.start();
    playback.wait();
    const auto d = playback.diagnostics();
    GRAFITE_CHECK(d.requested_frames == frames);
    GRAFITE_CHECK(d.processed_frames == frames && d.written_frames == frames);
    GRAFITE_CHECK(processor.total == frames);
    GRAFITE_CHECK(processor.calls == 16 && processor.last == 43);
    GRAFITE_CHECK(d.error == 0 && d.cleanup_error == 0);
    GRAFITE_CHECK(d.xruns == 0 && d.recoveries == 0);
    GRAFITE_CHECK(d.drained && !d.cancelled);
}

void test_continuous()
{
    CountingProcessor processor;
    AlsaPlayback playback(null_config(), processor, 64, std::nullopt);
    playback.start();
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(2);
    while (processor.published.load(std::memory_order_acquire) < 32 &&
           !playback.transfer_finished() &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const bool running = !playback.transfer_finished();
    playback.stop();
    const auto d = playback.diagnostics();
    if (!running || !d.continuous || d.requested_frames != 0 ||
        d.processed_frames < 32 * 64 || d.processed_frames != processor.total ||
        d.written_frames > d.processed_frames || !d.cancelled || d.drained ||
        d.error || d.cleanup_error || !playback.transfer_finished()) {
        throw std::runtime_error("Continuous ALSA null playback regression");
    }
}

void test_invalid_buffer()
{
    bool rejected = false;
    try {
        AlsaPlayback playback(null_config(), std::vector<float>(3));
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
    test_invalid_buffer();
    test_processor_playback();
    test_continuous();
    return 0;
}
