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

#include "grafite/backend/alsa/alsa_capture.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <limits>
#include <stdexcept>

namespace grafite::io::alsa {
namespace {

using Clock = std::chrono::steady_clock;
constexpr int wait_ms = 50;
constexpr auto progress_timeout = std::chrono::seconds(5);

PcmConfig validate_config(const PcmConfig& config)
{
    if (config.direction != Direction::capture ||
        config.format != Format::float32) {
        throw std::invalid_argument("Capture requires Float32 input PCM");
    }
    return config;
}

void check(int result, const char* operation)
{
    if (result < 0) {
        throw std::runtime_error(
            std::string(operation) + ": " + snd_strerror(result)
        );
    }
}

}  // namespace

AlsaCapture::AlsaCapture(
    const PcmConfig& requested, AudioInputSink& sink,
    FrameCount max_block_size, std::uint64_t frames
)
    : AlsaCapture(requested, sink, max_block_size,
                  std::optional<std::uint64_t>{frames})
{}

AlsaCapture::AlsaCapture(
    const PcmConfig& requested, AudioInputSink& sink,
    FrameCount max_block_size, std::optional<std::uint64_t> frames
)
    : pcm_(validate_config(requested)), sink_(sink)
{
    const auto& config = pcm_.config();
    if (config.sample_rate != requested.sample_rate) {
        throw std::runtime_error("Capture sample rate differs from requested");
    }
    if (max_block_size == 0 || (frames && *frames == 0)) {
        throw std::invalid_argument("Invalid capture block or frame count");
    }
    if (!delivered_frames_.is_lock_free()) {
        throw std::runtime_error("Capture progress counter must be lock-free");
    }
    block_size_ = std::min<std::uint64_t>(
        max_block_size, config.period_frames
    );
    if (block_size_ > std::numeric_limits<std::size_t>::max() /
                      config.channels) {
        throw std::invalid_argument("Capture buffer size overflow");
    }
    interleaved_.resize(block_size_ * config.channels);
    planar_.resize(config.channels, block_size_);
    diagnostics_.continuous = !frames.has_value();
    diagnostics_.requested_frames = frames.value_or(0);

    snd_pcm_sw_params_t* params = nullptr;
    snd_pcm_sw_params_alloca(&params);
    auto* handle = pcm_.pcm_;
    check(snd_pcm_sw_params_current(handle, params),
          "Read capture software parameters");
    check(snd_pcm_sw_params_set_avail_min(handle, params, block_size_),
          "Set capture minimum availability");
    check(snd_pcm_sw_params(handle, params),
          "Apply capture software parameters");
    check(snd_pcm_prepare(handle), "Prepare capture PCM");
}

AlsaCapture::~AlsaCapture()
{
    stop();
}

void AlsaCapture::start()
{
    if (started_ || stop_requested_.load(std::memory_order_relaxed)) {
        throw std::logic_error("Capture is one-shot");
    }
    worker_ = std::thread(&AlsaCapture::run, this);
    started_ = true;
}

void AlsaCapture::wait()
{
    if (worker_.joinable()) {
        worker_.join();
    }
}

void AlsaCapture::stop()
{
    stop_requested_.store(true, std::memory_order_relaxed);
    wait();
}

void AlsaCapture::run() noexcept
{
    auto* handle = pcm_.pcm_;
    auto& d = diagnostics_;
    const auto channels = pcm_.config().channels;
    const auto cancelled = [this] {
        return stop_requested_.load(std::memory_order_relaxed);
    };

    if (!cancelled()) {
        const int result = snd_pcm_start(handle);
        if (result < 0) {
            d.error = result;
        }
    }

    auto deadline = Clock::now() + progress_timeout;
    while (d.error == 0 &&
           (d.continuous || d.captured_frames < d.requested_frames) &&
           !cancelled()) {
        if (Clock::now() >= deadline) {
            d.error = -ETIMEDOUT;
            break;
        }
        const auto count = static_cast<snd_pcm_uframes_t>(
            d.continuous ? block_size_ :
                std::min<std::uint64_t>(block_size_,
                    d.requested_frames - d.captured_frames)
        );
        // Some virtual PCM implementations do not populate capture
        // samples. Clear the requested prefix before each read.
        std::fill_n(interleaved_.data(), count * channels, 0.0F);
        const auto received = snd_pcm_readi(
            handle, interleaved_.data(), count
        );
        ++d.read_calls;
        if (received > 0) {
            if (static_cast<snd_pcm_uframes_t>(received) > count) {
                d.error = -EIO;
                break;
            }
            if (static_cast<snd_pcm_uframes_t>(received) < count) {
                ++d.partial_reads;
            }
            const auto frames = static_cast<FrameCount>(received);
            d.captured_frames += frames;
            for (FrameCount i = 0; i < frames; ++i) {
                for (ChannelCount ch = 0; ch < channels; ++ch) {
                    planar_(ch, i) = interleaved_[i * channels + ch];
                }
            }
            // Complete delivery of the block even if cancellation arrives
            // during the read; never deliver uninitialized or stale tails.
            sink_.process_input(
                ConstAudioBufferView(
                    planar_.channel(0), channels, frames, block_size_
                ), frames
            );
            d.delivered_frames += frames;
            delivered_frames_.store(d.delivered_frames,
                                    std::memory_order_release);
            deadline = Clock::now() + progress_timeout;
            continue;
        }

        int result = static_cast<int>(received);
        if (result == 0 || result == -EAGAIN) {
            result = snd_pcm_wait(handle, wait_ms);
            if (result == 0) {
                ++d.wait_timeouts;
            }
            if (result >= 0 || result == -EAGAIN || result == -EINTR) {
                continue;
            }
        }
        if (result == -EINTR) {
            continue;
        }
        if (result == -EPIPE) {
            ++d.xruns;
            result = snd_pcm_prepare(handle);
            if (result >= 0 && !cancelled()) {
                result = snd_pcm_start(handle);
            }
            if (result >= 0) {
                if (!cancelled()) {
                    ++d.recoveries;
                }
                continue;
            }
        }
        // Suspend, disconnect and other unexpected errors are terminal.
        d.error = result;
    }

    transfer_finished_.store(true, std::memory_order_release);
    d.cancelled = cancelled() && d.error == 0 &&
                  (d.continuous || d.captured_frames < d.requested_frames);
    const int result = snd_pcm_drop(handle);
    if (result < 0) {
        d.cleanup_error = result;
    }
}

}  // namespace grafite::io::alsa
