// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_SIGNAL_ENABLE_HPP
#define GRAFITE_DSP_SIGNAL_ENABLE_HPP

#include <stdexcept>

#include "grafite/control/parameter_smoother.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

/// Independent sample-accurate signal enable with a shared linear ramp.
/// Does not stop or reset its upstream source; does not store its level.
class SignalEnableNode final : public Node {
public:
    static constexpr ParameterId enabled_id{1};
    static constexpr double default_transition_seconds = 0.005;

    explicit SignalEnableNode(ChannelCount channels = 1, double enabled = 1,
                              double transition_seconds = default_transition_seconds)
        : parameters_({{enabled_id, "enabled", "Enabled", "", 0, 1, enabled,
                        {{0, "off"}, {1, "on"}}}}), smoother_(transition_seconds)
    {
        if (!channels || transition_seconds > 1)
            throw std::invalid_argument("Invalid signal enable configuration");
        (void)add_audio_input(channels);
        (void)add_audio_output(channels);
        (void)add_event_input();
        reset();
    }

    [[nodiscard]] std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index) const noexcept override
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
        smoother_.prepare(spec.sample_rate);
        reset();
    }

    void reset() noexcept override
    {
        parameters_.reset();
        smoother_.reset(parameters_.value(0));
    }

    [[nodiscard]] bool supports_realtime_reset() const noexcept override
    { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        const auto events = context.event_input(EventInputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() && events[cursor].frame_offset() <= i) {
                if (events[cursor].frame_offset() == i &&
                    parameters_.apply(events[cursor]) == ParameterUpdate::applied)
                    initialize_smoother(events[cursor], enabled_id,
                                         parameters_.value(0), smoother_);
                ++cursor;
            }
            smoother_.set_target(parameters_.value(0));
            const auto gain = static_cast<Sample>(smoother_.next());
            for (ChannelCount ch = 0; ch < output.channels(); ++ch)
                output(ch, i) = gain == 0 ? Sample{0} : input(ch, i) * gain;
        }
    }

private:
    ParameterBank parameters_;
    ParameterSmoother smoother_;
};

} // namespace grafite::dsp

#endif // GRAFITE_DSP_SIGNAL_ENABLE_HPP
