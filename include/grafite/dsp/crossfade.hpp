// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_CROSSFADE_HPP
#define GRAFITE_DSP_CROSSFADE_HPP

#include <cmath>

#include "grafite/control/parameter_smoother.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

/// Linear blend of two mono signals in the same unit.
/// A nonfinite operand is treated as zero. No normalization or clipping.
class CrossfadeNode final : public Node {
public:
    static constexpr ParameterId mix_id{1};

    explicit CrossfadeNode(double mix = 0, double smoothing_seconds = 0.02)
        : parameters_({{mix_id, "mix", "Mix", "ratio", 0, 1, mix}}),
          smoother_(smoothing_seconds)
    {
        (void)add_audio_input(1);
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
        smoother_.reset(parameters_.value(0));
    }

    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto a = context.audio_input(AudioInputIndex{0});
        const auto b = context.audio_input(AudioInputIndex{1});
        auto output = context.audio_output(AudioOutputIndex{0});
        const auto events = context.event_input(EventInputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() && events[cursor].frame_offset() <= i) {
                const auto& e = events[cursor++];
                if (e.frame_offset() == i &&
                    parameters_.apply(e) == ParameterUpdate::applied)
                    initialize_smoother(e, mix_id, parameters_.value(0), smoother_);
            }
            smoother_.set_target(parameters_.value(0));
            const double mix = smoother_.next();
            const double x = a(0, i), y = b(0, i);
            output(0, i) = static_cast<Sample>(std::lerp(
                std::isfinite(x) ? x : 0.0, std::isfinite(y) ? y : 0.0, mix));
        }
    }

private:
    ParameterBank parameters_;
    ParameterSmoother smoother_;
};

} // namespace grafite::dsp

#endif // GRAFITE_DSP_CROSSFADE_HPP
