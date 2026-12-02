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

#ifndef GRAFITE_DSP_GAIN_HPP
#define GRAFITE_DSP_GAIN_HPP

#include <stdexcept>

#include "grafite/control/parameter_bank.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

/// Multichannel gain with a sample-accurate scalar control input.
/// Gain is a linear amplitude ratio (0..4); changes are immediate steps,
/// not ramps. No smoothing or clipping of audio samples is performed.
class GainNode final : public Node {
public:
    static constexpr ParameterId gain_id{1};

    explicit GainNode(ChannelCount channels, double initial_gain = 1.0)
        : parameters_({{gain_id, "gain", "Gain", "ratio", 0.0, 4.0,
                        initial_gain}})
    {
        if (channels == 0) {
            throw std::invalid_argument("Gain requires at least one channel");
        }
        (void)add_audio_input(channels);
        (void)add_audio_output(channels);
        (void)add_event_input();
    }

    [[nodiscard]]
    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index
    ) const noexcept override
    {
        return index.value == 0 ? parameters_.descriptors() :
            std::span<const ParameterDescriptor>{};
    }

    void prepare(const ProcessSpec&) override { reset(); }
    void reset() noexcept override { parameters_.reset(); }

    /// Events must be ordered by nondecreasing block-relative offset.
    /// Apply all events at a sample before processing it; last valid
    /// update wins for equal offsets. Unknown/range-invalid events are
    /// ignored, and out-of-block events do not change state.
    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        const auto events = context.event_input(EventInputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() && events[cursor].frame_offset() <= i) {
                if (events[cursor].frame_offset() == i) {
                    (void)parameters_.apply(events[cursor]);
                }
                ++cursor;
            }
            const auto gain = static_cast<Sample>(parameters_.value(0));
            for (ChannelCount ch = 0; ch < output.channels(); ++ch) {
                output(ch, i) = input(ch, i) * gain;
            }
        }
    }

private:
    ParameterBank parameters_;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_GAIN_HPP
