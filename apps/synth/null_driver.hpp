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

#ifndef GRAFITE_SYNTH_NULL_DRIVER_HPP
#define GRAFITE_SYNTH_NULL_DRIVER_HPP

#include <array>
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>

#include "grafite/io/audio_processor.hpp"

namespace grafite::app::synth {

/// Discard output; either pace blocks on a software clock or render
/// synchronously for deterministic offline tests. Not a hardware clock
/// or latency model. One-shot, with synchronous stop/join.
class NullDriver {
public:
    NullDriver(io::AudioProcessor& processor, ChannelCount channels,
               FrameCount block, double rate, bool paced = true)
        : processor_(processor), buffer_(channels, block), block_(block),
          period_(std::chrono::duration_cast<Clock::duration>(
              std::chrono::duration<double>(block / rate))), paced_(paced)
    {
        if (!block || !channels || period_ <= Clock::duration::zero())
            throw std::invalid_argument("Invalid null driver configuration");
    }

    ~NullDriver() { stop(); }
    NullDriver(const NullDriver&) = delete;
    NullDriver& operator=(const NullDriver&) = delete;

    void start()
    {
        if (started_) throw std::logic_error("Null driver is one-shot");
        started_ = true;
        running_.store(true, std::memory_order_relaxed);
        if (paced_) worker_ = std::thread([this] { run(); });
    }

    void stop()
    {
        running_.store(false, std::memory_order_relaxed);
        if (worker_.joinable()) worker_.join();
    }

    /// Synchronous owner only, never while the paced worker is active.
    void render(FrameCount frames)
    {
        if (paced_ || !running_.load(std::memory_order_relaxed) ||
            frames > block_)
            throw std::logic_error("Invalid synchronous null render");
        process(frames);
    }

    [[nodiscard]] ConstAudioBufferView output() const noexcept
    {
        return buffer_.view(); // stopped or synchronous owner only
    }

private:
    using Clock = std::chrono::steady_clock;

    void process(FrameCount frames) noexcept
    {
        std::array<AudioBufferView, 1> outputs{buffer_.view()};
        processor_.process({}, outputs, frames);
    }

    void run() noexcept
    {
        auto next = Clock::now();
        while (running_.load(std::memory_order_relaxed)) {
            process(block_);
            next += period_;
            // Do not render a burst of missed blocks after a scheduler stall.
            const auto now = Clock::now();
            if (next < now) next = now + period_;
            std::this_thread::sleep_until(next);
        }
    }

    io::AudioProcessor& processor_;
    AudioBuffer buffer_;
    FrameCount block_;
    Clock::duration period_;
    bool paced_, started_ = false;
    std::atomic<bool> running_{false};
    std::thread worker_;
};

}  // namespace grafite::app::synth

#endif
