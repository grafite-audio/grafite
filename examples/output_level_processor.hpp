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

#ifndef GRAFITE_EXAMPLES_OUTPUT_LEVEL_PROCESSOR_HPP
#define GRAFITE_EXAMPLES_OUTPUT_LEVEL_PROCESSOR_HPP

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "grafite/io/audio_processor.hpp"

namespace grafite::examples {

/// Measures samples produced by a processor without changing them.
/// Only the serial audio thread updates the statistics. Read them
/// on the control thread after processing has stopped.
class OutputLevelProcessor final : public io::AudioProcessor {
public:
    explicit OutputLevelProcessor(io::AudioProcessor& processor) noexcept
        : processor_(processor)
    {
    }

    void begin_render_batch(std::optional<io::HostTime> time) noexcept override
    {
        processor_.begin_render_batch(time);
    }

    void end_render_batch() noexcept override
    {
        processor_.end_render_batch();
    }

    void process(
        std::span<const ConstAudioBufferView> inputs,
        std::span<AudioBufferView> outputs,
        FrameCount frames
    ) noexcept override
    {
        processor_.process(inputs, outputs, frames);
        for (const auto& bus : outputs) {
            for (ChannelCount ch = 0; ch < bus.channels(); ++ch) {
                for (FrameCount i = 0; i < frames; ++i) {
                    const double sample = bus(ch, i);
                    if (std::isfinite(sample)) {
                        sum_squares_ += sample * sample;
                        peak_ = std::max(peak_, std::abs(sample));
                        ++samples_;
                    } else {
                        ++nonfinite_;
                    }
                }
            }
        }
    }

    [[nodiscard]] std::uint64_t samples() const noexcept
    {
        return samples_;
    }

    [[nodiscard]] std::uint64_t nonfinite() const noexcept
    {
        return nonfinite_;
    }

    [[nodiscard]] double rms() const noexcept
    {
        return samples_ == 0 ? 0.0 :
            std::sqrt(sum_squares_ / static_cast<double>(samples_));
    }

    [[nodiscard]] double peak() const noexcept
    {
        return peak_;
    }

private:
    io::AudioProcessor& processor_;
    std::uint64_t samples_ = 0;
    std::uint64_t nonfinite_ = 0;
    double sum_squares_ = 0.0;
    double peak_ = 0.0;
};

}  // namespace grafite::examples

#endif  // GRAFITE_EXAMPLES_OUTPUT_LEVEL_PROCESSOR_HPP
