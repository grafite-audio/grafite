// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_FREQUENCY_TRACKING_HPP
#define GRAFITE_DSP_FREQUENCY_TRACKING_HPP

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "grafite/control/parameter_smoother.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

/// Convert positive Hz to a relative octave CV, with smoothed tracking
/// depth. Invalid or zero frequency is neutral; zero depth is exact zero.
/// The logarithmic deviation is bounded to +/-16 octaves before scaling.
class FrequencyTrackingNode final : public Node {
public:
    static constexpr ParameterId depth_id{1};
    static constexpr double maximum_octaves = 16;

    explicit FrequencyTrackingNode(double reference_hz = 440,
                                   double depth = 0,
                                   double smoothing_seconds = 0.02)
        : reference_hz_(reference_hz),
          parameters_({{depth_id, "depth", "Tracking depth", "ratio",
                        0, 1, depth}}), smoother_(smoothing_seconds)
    {
        if (!std::isfinite(reference_hz) ||
            reference_hz < 0.1 || reference_hz > 20000)
            throw std::invalid_argument("Invalid tracking reference frequency");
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
        last_hz_ = -1;
        octaves_ = 0;
    }

    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        const auto events = context.event_input(EventInputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() && events[cursor].frame_offset() <= i) {
                const auto& e = events[cursor++];
                if (e.frame_offset() == i &&
                    parameters_.apply(e) == ParameterUpdate::applied)
                    initialize_smoother(e, depth_id, parameters_.value(0), smoother_);
            }
            smoother_.set_target(parameters_.value(0));
            const double depth = smoother_.next();
            const double hz = input(0, i);
            if (depth == 0 || !std::isfinite(hz) || hz <= 0) {
                output(0, i) = 0;
                continue;
            }
            if (hz != last_hz_) {
                octaves_ = std::clamp(std::log2(hz / reference_hz_),
                                      -maximum_octaves, maximum_octaves);
                last_hz_ = hz;
            }
            output(0, i) = static_cast<Sample>(depth * octaves_);
        }
    }

private:
    const double reference_hz_;
    ParameterBank parameters_;
    ParameterSmoother smoother_;
    double last_hz_ = -1, octaves_ = 0;
};

} // namespace grafite::dsp

#endif // GRAFITE_DSP_FREQUENCY_TRACKING_HPP
