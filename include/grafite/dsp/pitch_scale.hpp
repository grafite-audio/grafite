// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_PITCH_SCALE_HPP
#define GRAFITE_DSP_PITCH_SCALE_HPP

#include <cmath>
#include <limits>
#include "grafite/control/parameter_smoother.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

/// Mono frequency in Hz, scaled by a discrete octave and continuous
/// cents offset. No oscillator state, Nyquist clamp or note policy.
/// Smooth the combined linear ratio; initialization acts immediately.
class PitchScaleNode final : public Node {
public:
    static constexpr ParameterId range_id{1}, cents_id{2};

    explicit PitchScaleNode(double range = 3, double cents = 0,
                            double smoothing_seconds = 0.02)
        : parameters_({
            {range_id, "range", "Octave range", "", 0, 5, range,
             {{0, "down_3"}, {1, "down_2"}, {2, "down_1"},
              {3, "unison"}, {4, "up_1"}, {5, "up_2"}}},
            {cents_id, "cents", "Fine tuning", "cent", -100, 100, cents}}),
          smoother_(smoothing_seconds)
    {
        (void)add_audio_input(1);
        (void)add_audio_output(1);
        (void)add_event_input();
        reset();
    }

    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index) const noexcept override
    {
        return index.value == 0 ? parameters_.descriptors() :
            std::span<const ParameterDescriptor>{};
    }

    std::optional<double> parameter_target(
        EventInputIndex index, ParameterId id) const noexcept override
    {
        return index.value == 0 ? parameters_.target(id) : std::nullopt;
    }

    void prepare(const ProcessSpec& spec) override
    {
        smoother_.prepare(spec.sample_rate);
        reset();
    }

    void reset() noexcept override
    {
        parameters_.reset();
        smoother_.reset(ratio());
    }

    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        const auto events = context.event_input(EventInputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            bool changed = false;
            while (cursor < events.size() && events[cursor].frame_offset() <= i) {
                const auto& e = events[cursor++];
                if (e.frame_offset() != i ||
                    parameters_.apply(e) != ParameterUpdate::applied) continue;
                changed = true;
                const auto update = event::ParameterEvent::decode(e);
                if (update && update->initialize) smoother_.reset(ratio());
            }
            if (changed) smoother_.set_target(ratio());
            const double scale = smoother_.next();
            const double hz = input(0, i);
            const double result = hz * scale;
            output(0, i) = std::isfinite(hz) && hz >= 0 &&
                std::isfinite(result) &&
                result <= std::numeric_limits<Sample>::max() ?
                static_cast<Sample>(result) : 0;
        }
    }

private:
    double ratio() const noexcept
    {
        return std::exp2(parameters_.value(0) - 3 +
                         parameters_.value(1) / 1200);
    }

    ParameterBank parameters_;
    ParameterSmoother smoother_;
};

} // namespace grafite::dsp

#endif // GRAFITE_DSP_PITCH_SCALE_HPP
