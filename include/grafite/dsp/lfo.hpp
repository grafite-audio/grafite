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

#ifndef GRAFITE_DSP_LFO_HPP
#define GRAFITE_DSP_LFO_HPP

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

#include "grafite/control/parameter_bank.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

/// Free-running bipolar sine LFO. Rate (Hz) is an event parameter,
/// applied at the sample offset without resetting phase. Reset starts
/// at phase zero. Rate zero holds current phase; effective rate cannot
/// exceed Nyquist. Depth and offset are separate control-math nodes.
class LfoNode final : public Node {
public:
    static constexpr ParameterId rate_id{1};

    explicit LfoNode(double initial_rate = 5)
        : parameters_({{rate_id, "rate", "Rate", "Hz", 0, 100,
                        initial_rate}})
    {
        (void)add_event_input();
        (void)add_audio_output(1);
    }

    [[nodiscard]]
    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index
    ) const noexcept override
    {
        return index.value == 0 ? parameters_.descriptors() :
            std::span<const ParameterDescriptor>{};
    }

    [[nodiscard]] std::optional<double> parameter_target(
        EventInputIndex index, ParameterId id) const noexcept override
    {
        return index.value == 0 ? parameters_.target(id) : std::nullopt;
    }

    void prepare(const ProcessSpec& spec) override
    {
        if (!std::isfinite(spec.sample_rate) || spec.sample_rate <= 0) {
            throw std::invalid_argument("Invalid LFO sample rate");
        }
        rate_ = spec.sample_rate;
        reset();
    }

    void reset() noexcept override
    {
        parameters_.reset();
        phase_ = 0;
    }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto events = context.event_input(EventInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() &&
                   events[cursor].frame_offset() <= i) {
                if (events[cursor].frame_offset() == i) {
                    (void)parameters_.apply(events[cursor]);
                }
                ++cursor;
            }
            output(0, i) = static_cast<Sample>(
                std::sin(2 * std::numbers::pi_v<double> * phase_));
            phase_ += std::min(parameters_.value(0), rate_ * 0.5) / rate_;
            if (phase_ >= 1) phase_ -= 1;
        }
    }

private:
    ParameterBank parameters_;
    double rate_ = 48000, phase_ = 0;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_LFO_HPP
