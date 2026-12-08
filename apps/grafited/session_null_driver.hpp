// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITED_SESSION_NULL_DRIVER_HPP
#define GRAFITED_SESSION_NULL_DRIVER_HPP

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>

#include "grafite/core/process_context.hpp"
#include "grafite/io/audio_processor.hpp"

namespace grafite::daemon {

/// Software-paced, arbitrary logical audio buses. Inputs are zero-filled
/// throughout the run; output is discarded. Views and storage are stable.
class SessionNullDriver {
public:
    SessionNullDriver(io::AudioProcessor& processor,
                      const std::vector<ChannelCount>& inputs,
                      const std::vector<ChannelCount>& outputs,
                      const ProcessSpec& spec)
        : processor_(processor), frames_(spec.max_block_size),
          period_(std::chrono::duration_cast<Clock::duration>(
              std::chrono::duration<double>(frames_ / spec.sample_rate)))
    {
        if (!frames_ || period_ <= Clock::duration::zero())
            throw std::invalid_argument("Invalid session null driver");
        input_buffers_.reserve(inputs.size());
        output_buffers_.reserve(outputs.size());
        for (auto channels : inputs) input_buffers_.emplace_back(channels, frames_);
        for (auto channels : outputs) output_buffers_.emplace_back(channels, frames_);
        for (const auto& buffer : input_buffers_) input_views_.push_back(buffer.view());
        for (auto& buffer : output_buffers_) output_views_.push_back(buffer.view());
    }

    ~SessionNullDriver() { stop(); }
    SessionNullDriver(const SessionNullDriver&) = delete;
    SessionNullDriver& operator=(const SessionNullDriver&) = delete;

    void start()
    {
        if (started_) throw std::logic_error("Session null driver is one-shot");
        started_ = true;
        running_.store(true, std::memory_order_relaxed);
        worker_ = std::thread([this] {
            auto next = Clock::now();
            while (running_.load(std::memory_order_relaxed)) {
                processor_.process(input_views_, output_views_, frames_);
                next += period_;
                const auto now = Clock::now();
                if (next < now) next = now + period_;
                std::this_thread::sleep_until(next);
            }
        });
    }

    void stop() noexcept
    {
        running_.store(false, std::memory_order_relaxed);
        if (worker_.joinable()) worker_.join();
    }

private:
    using Clock = std::chrono::steady_clock;
    io::AudioProcessor& processor_;
    FrameCount frames_;
    Clock::duration period_;
    std::vector<AudioBuffer> input_buffers_, output_buffers_;
    std::vector<ConstAudioBufferView> input_views_;
    std::vector<AudioBufferView> output_views_;
    bool started_ = false;
    std::atomic<bool> running_{false};
    std::thread worker_;
};

}  // namespace grafite::daemon

#endif
