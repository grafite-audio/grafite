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

#include "grafite/backend/alsa/alsa_playback.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <cerrno>
#include <chrono>
#include <stdexcept>
#include <utility>

namespace grafite::io::alsa {
namespace {

using Clock = std::chrono::steady_clock;
constexpr int wait_ms = 50;
constexpr auto progress_timeout = std::chrono::seconds(5);

PcmConfig validate_config(const PcmConfig& config)
{
    if (config.direction != Direction::playback ||
        config.format != Format::float32) {
        throw std::invalid_argument("Playback requires Float32 output PCM");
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

AlsaPlayback::AlsaPlayback(
    const PcmConfig& requested, std::vector<float> samples
)
    : pcm_(validate_config(requested)), samples_(std::move(samples))
{
    const auto& config = pcm_.config();
    if (config.sample_rate != requested.sample_rate) {
        throw std::runtime_error("Playback sample rate differs from source");
    }
    if (samples_.empty() || samples_.size() % config.channels != 0) {
        throw std::invalid_argument("Invalid interleaved playback buffer");
    }
    diagnostics_.requested_frames = samples_.size() / config.channels;
    prepare();
}

AlsaPlayback::AlsaPlayback(
    const PcmConfig& requested, AudioProcessor& processor,
    FrameCount max_block_size, std::optional<std::uint64_t> frames
)
    : pcm_(validate_config(requested)), processor_(&processor)
{
    const auto& config = pcm_.config();
    if (config.sample_rate != requested.sample_rate) {
        throw std::runtime_error("Playback sample rate differs from source");
    }
    if (max_block_size == 0 || (frames && *frames == 0)) {
        throw std::invalid_argument("Invalid playback block or frame count");
    }
    block_size_ = std::min<std::uint64_t>(
        max_block_size, config.period_frames
    );
    if (block_size_ > std::numeric_limits<std::size_t>::max() /
                      config.channels) {
        throw std::invalid_argument("Playback buffer size overflow");
    }
    planar_.resize(config.channels, block_size_);
    samples_.resize(block_size_ * config.channels);
    diagnostics_.continuous = !frames.has_value();
    diagnostics_.requested_frames = frames.value_or(0);
    prepare();
}

void AlsaPlayback::prepare()
{
    const auto& config = pcm_.config();
    // Prime the stream with up to a buffer minus one period before
    // automatic start. Short finite streams may start earlier.
    snd_pcm_sw_params_t* params = nullptr;
    snd_pcm_sw_params_alloca(&params);
    auto* handle = pcm_.pcm_;
    check(snd_pcm_sw_params_current(handle, params), "Read PCM software parameters");
    const auto threshold = static_cast<snd_pcm_uframes_t>(
        diagnostics_.continuous ? config.buffer_frames - config.period_frames :
            std::min<std::uint64_t>(diagnostics_.requested_frames,
                config.buffer_frames - config.period_frames)
    );
    check(snd_pcm_sw_params_set_start_threshold(handle, params, threshold),
          "Set PCM start threshold");
    check(snd_pcm_sw_params_set_avail_min(handle, params, config.period_frames),
          "Set PCM minimum availability");
    check(snd_pcm_sw_params(handle, params), "Apply PCM software parameters");
    check(snd_pcm_prepare(handle), "Prepare playback PCM");
}

AlsaPlayback::~AlsaPlayback()
{
    stop();
}

void AlsaPlayback::start()
{
    if (started_ || stop_requested_.load(std::memory_order_relaxed)) {
        throw std::logic_error("Playback is one-shot");
    }
    worker_ = std::thread(&AlsaPlayback::run, this);
    started_ = true;
}

void AlsaPlayback::wait()
{
    if (worker_.joinable()) {
        worker_.join();
    }
}

void AlsaPlayback::stop()
{
    stop_requested_.store(true, std::memory_order_relaxed);
    wait();
}

void AlsaPlayback::run() noexcept
{
    auto* handle = pcm_.pcm_;
    auto& d = diagnostics_;
    const auto& config = pcm_.config();
    const auto cancelled = [this] {
        return stop_requested_.load(std::memory_order_relaxed);
    };

    // In processor mode, keep the unwritten suffix of each rendered
    // block across partial transfers, EAGAIN and recovery.
    std::uint64_t pending_offset = 0;
    std::uint64_t pending_frames = 0;
    auto deadline = Clock::now() + progress_timeout;
    while ((d.continuous || d.written_frames < d.requested_frames) &&
           !cancelled()) {
        if (Clock::now() >= deadline) {
            d.error = -ETIMEDOUT;
            break;
        }
        if (processor_ != nullptr && pending_frames == 0) {
            const auto frames = static_cast<FrameCount>(
                d.continuous ? block_size_ :
                    std::min<std::uint64_t>(block_size_,
                        d.requested_frames - d.written_frames)
            );
            std::array<AudioBufferView, 1> outputs{planar_.view()};
            processor_->process({}, outputs, frames);
            for (FrameCount i = 0; i < frames; ++i) {
                for (ChannelCount ch = 0; ch < config.channels; ++ch) {
                    samples_[i * config.channels + ch] = planar_(ch, i);
                }
            }
            d.processed_frames += frames;
            pending_offset = 0;
            pending_frames = frames;
        }
        const auto count = static_cast<snd_pcm_uframes_t>(
            processor_ != nullptr ? pending_frames :
                std::min<std::uint64_t>(config.period_frames,
                    d.requested_frames - d.written_frames)
        );
        const auto offset = processor_ != nullptr ?
            pending_offset : d.written_frames;
        const auto* data = samples_.data() + offset * config.channels;
        const auto written = snd_pcm_writei(handle, data, count);
        ++d.write_calls;
        if (written > 0) {
            if (static_cast<snd_pcm_uframes_t>(written) > count) {
                d.error = -EIO;
                break;
            }
            if (static_cast<snd_pcm_uframes_t>(written) < count) {
                ++d.partial_writes;
            }
            d.written_frames += static_cast<std::uint64_t>(written);
            if (processor_ != nullptr) {
                pending_offset += static_cast<std::uint64_t>(written);
                pending_frames -= static_cast<std::uint64_t>(written);
            }
            deadline = Clock::now() + progress_timeout;
            continue;
        }

        int result = static_cast<int>(written);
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
            if (result >= 0) {
                ++d.recoveries;
                continue;
            }
        }
        // Suspend, disconnect and other unexpected errors are terminal
        // in this increment. Do not retry indefinitely.
        d.error = result;
        break;
    }

    transfer_finished_.store(true, std::memory_order_release);

    if (!d.continuous && !cancelled() && d.error == 0 &&
        d.written_frames == d.requested_frames) {
        // Nonblocking drain can return EAGAIN until playback completes.
        // Some plugins implement drain internally; their execution time
        // is not controlled by this application's polling deadline.
        deadline = Clock::now() + progress_timeout;
        while (!cancelled()) {
            const int result = snd_pcm_drain(handle);
            if (result == 0 ||
                (result == -EAGAIN &&
                 snd_pcm_state(handle) == SND_PCM_STATE_SETUP)) {
                d.drained = true;
                break;
            }
            if (result != -EAGAIN && result != -EINTR) {
                if (result == -EPIPE) {
                    ++d.xruns;
                }
                d.error = result;
                break;
            }
            if (Clock::now() >= deadline) {
                d.error = -ETIMEDOUT;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (snd_pcm_state(handle) == SND_PCM_STATE_SETUP) {
                d.drained = true;
                break;
            }
        }
    }

    if (!d.drained) {
        d.cancelled = cancelled() && d.error == 0;
        const int result = snd_pcm_drop(handle);
        if (result < 0) {
            d.cleanup_error = result;
        }
    }
}

}  // namespace grafite::io::alsa
