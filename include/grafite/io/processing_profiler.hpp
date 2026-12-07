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

#ifndef GRAFITE_IO_PROCESSING_PROFILER_HPP
#define GRAFITE_IO_PROCESSING_PROFILER_HPP

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "grafite/io/audio_processor.hpp"

namespace grafite::io {

struct TimingQuantiles {
    double p95 = 0, p99 = 0, p999 = 0;
};

struct ProcessingProfile {
    std::uint64_t blocks = 0, frames = 0, over_budget = 0;
    std::size_t retained = 0;
    double mean_us = 0, max_us = 0;
    double mean_load_pct = 0, max_load_pct = 0;
    TimingQuantiles time_us, load_pct;
};

/// One processing owner. Preallocate bounded sample storage; record() does
/// not allocate or synchronize. Totals and maxima cover all nonzero calls.
/// Quantiles cover only the retained prefix (report retained vs blocks).
/// Load is elapsed / nominal frame budget, not CPU utilization or actual
/// backend deadline. Inspect or reset only while stopped or by the owner.
class ProcessingProfiler {
public:
    explicit ProcessingProfiler(double sample_rate,
                                std::size_t capacity = 65536)
        : rate_(checked_rate(sample_rate)), samples_(capacity)
    {}

    void record(FrameCount frames, std::chrono::nanoseconds elapsed) noexcept
    {
        if (!frames) return;
        const double us = std::max(0.0, elapsed.count() / 1000.0);
        const double budget = 1e6 * static_cast<double>(frames) / rate_;
        const double load = 100.0 * us / budget;
        if (retained_ < samples_.size()) {
            samples_[retained_++] = {us, load};
        }
        ++blocks_;
        frames_ += frames;
        total_us_ += us;
        budget_us_ += budget;
        max_us_ = std::max(max_us_, us);
        max_load_ = std::max(max_load_, load);
        if (us > budget) ++over_budget_;
    }

    /// Does not clear or reallocate sample storage.
    void reset() noexcept
    {
        blocks_ = frames_ = over_budget_ = 0;
        retained_ = 0;
        total_us_ = budget_us_ = max_us_ = max_load_ = 0;
    }

    /// Non-real-time: allocates and sorts copies, using nearest-rank quantiles.
    [[nodiscard]] ProcessingProfile summary() const
    {
        ProcessingProfile result;
        result.blocks = blocks_;
        result.frames = frames_;
        result.over_budget = over_budget_;
        result.retained = retained_;
        result.mean_us = blocks_ ? total_us_ / blocks_ : 0;
        result.max_us = max_us_;
        result.mean_load_pct = budget_us_ ? 100 * total_us_ / budget_us_ : 0;
        result.max_load_pct = max_load_;
        std::vector<double> times, loads;
        times.reserve(retained_);
        loads.reserve(retained_);
        for (std::size_t i = 0; i < retained_; ++i) {
            times.push_back(samples_[i].us);
            loads.push_back(samples_[i].load);
        }
        result.time_us = quantiles(times);
        result.load_pct = quantiles(loads);
        return result;
    }

private:
    struct Measurement { double us = 0, load = 0; };

    static double checked_rate(double rate)
    {
        if (!std::isfinite(rate) || rate <= 0) {
            throw std::invalid_argument("Invalid profiling sample rate");
        }
        return rate;
    }

    static TimingQuantiles quantiles(std::vector<double>& values)
    {
        if (values.empty()) return {};
        std::sort(values.begin(), values.end());
        const auto rank = [&](double q) {
            return values[static_cast<std::size_t>(
                std::ceil(q * values.size())) - 1];
        };
        return {rank(0.95), rank(0.99), rank(0.999)};
    }

    const double rate_;
    std::vector<Measurement> samples_;
    std::size_t retained_ = 0;
    std::uint64_t blocks_ = 0, frames_ = 0, over_budget_ = 0;
    double total_us_ = 0, budget_us_ = 0, max_us_ = 0, max_load_ = 0;
};

/// Opt-in adapter for any AudioProcessor. Measures wall time around the
/// wrapped call, excluding backend work and profiler bookkeeping. Clock
/// cost and scheduler preemption may affect measurements; no RT guarantee
/// is made about the platform implementation of steady_clock.
class ProfiledAudioProcessor final : public AudioProcessor {
public:
    ProfiledAudioProcessor(AudioProcessor& inner, ProcessingProfiler& profiler)
        : inner_(inner), profiler_(profiler)
    {}

    void begin_render_batch(std::optional<HostTime> time) noexcept override
    {
        inner_.begin_render_batch(time);
    }

    void end_render_batch() noexcept override
    {
        inner_.end_render_batch();
    }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        if (!frames) return;
        const auto start = std::chrono::steady_clock::now();
        inner_.process(inputs, outputs, frames);
        const auto end = std::chrono::steady_clock::now();
        profiler_.record(frames,
            std::chrono::duration_cast<std::chrono::nanoseconds>(end - start));
    }

private:
    AudioProcessor& inner_;
    ProcessingProfiler& profiler_;
};

}  // namespace grafite::io

#endif  // GRAFITE_IO_PROCESSING_PROFILER_HPP
