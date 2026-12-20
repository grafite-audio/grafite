// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_FREQUENCY_SOURCE_HPP
#define GRAFITE_DSP_FREQUENCY_SOURCE_HPP

#include <cmath>
#include <stdexcept>

#include "grafite/control/parameter_smoother.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

/// Mono frequency routing in Hz: follow the input or use a local scalar.
/// A separate low register scales either source. No oscillator phase,
/// MIDI interpretation or Nyquist policy; subsequent tuning is external.
class FrequencySourceNode final : public Node {
public:
    static constexpr ParameterId mode_id{1}, frequency_id{2}, range_id{3};
    static constexpr double default_low_ratio = 1.0 / 64;
    static constexpr double default_smoothing_seconds = 0.02;

    explicit FrequencySourceNode(double mode = 0, double frequency = 440,
                                 double range = 0,
                                 double low_ratio = default_low_ratio,
                                 double smoothing_seconds = default_smoothing_seconds)
        : parameters_({
            {mode_id, "mode", "Frequency mode", "", 0, 1, mode,
             {{0, "follow"}, {1, "fixed"}}},
            {frequency_id, "frequency", "Fixed frequency", "Hz", 0.1, 20000,
             frequency},
            {range_id, "range", "Frequency register", "", 0, 1, range,
             {{0, "normal"}, {1, "low"}}}}),
          low_ratio_(low_ratio), mode_(smoothing_seconds),
          frequency_(smoothing_seconds), range_(smoothing_seconds)
    {
        if (!std::isfinite(low_ratio) || low_ratio <= 0 || low_ratio > 1)
            throw std::invalid_argument("Invalid low frequency ratio");
        (void)add_audio_input(1);
        (void)add_audio_output(1);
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
        mode_.prepare(spec.sample_rate);
        frequency_.prepare(spec.sample_rate);
        range_.prepare(spec.sample_rate);
        reset();
    }

    void reset() noexcept override
    {
        parameters_.reset();
        mode_.reset(parameters_.value(0));
        frequency_.reset(parameters_.value(1));
        range_.reset(parameters_.value(2));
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
            bool changed = false;
            while (cursor < events.size() && events[cursor].frame_offset() <= i) {
                const auto& e = events[cursor++];
                if (e.frame_offset() != i ||
                    parameters_.apply(e) != ParameterUpdate::applied) continue;
                changed = true;
                initialize_smoother(e, mode_id, parameters_.value(0), mode_);
                initialize_smoother(e, frequency_id, parameters_.value(1), frequency_);
                initialize_smoother(e, range_id, parameters_.value(2), range_);
            }
            if (changed) {
                mode_.set_target(parameters_.value(0));
                frequency_.set_target(parameters_.value(1));
                range_.set_target(parameters_.value(2));
            }
            const double mix = mode_.next();
            const double fixed = frequency_.next();
            const double low = range_.next();
            const double hz = input(0, i);
            const double follow = std::isfinite(hz) && hz >= 0 ? hz : 0;
            const double selected = std::lerp(follow, fixed, mix);
            output(0, i) = static_cast<Sample>(
                selected * std::lerp(1.0, low_ratio_, low));
        }
    }

private:
    ParameterBank parameters_;
    const double low_ratio_;
    ParameterSmoother mode_, frequency_, range_;
};

} // namespace grafite::dsp

#endif // GRAFITE_DSP_FREQUENCY_SOURCE_HPP
