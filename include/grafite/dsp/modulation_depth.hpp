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

#ifndef GRAFITE_DSP_MODULATION_DEPTH_HPP
#define GRAFITE_DSP_MODULATION_DEPTH_HPP

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

#include "grafite/control/parameter_smoother.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

enum class ModulationShape { bipolar, ratio, attenuation };

/// Transform a mono bipolar modulation signal x in [-1,1].
/// bipolar: depth*x; ratio: 1+depth*x; attenuation: 1-depth+depth*x.
/// Attenuation depth <= 0.5 keeps output in [0,1]; ratio <= 1.
/// Optional linear depth smoothing; events do not reset upstream phase.
/// Nonfinite input yields zero output; finite input is clamped.
/// Unit and maximum are declared at construction, not inferred.
class ModulationDepthNode final : public Node {
public:
    static constexpr ParameterId depth_id{1};

    ModulationDepthNode(ModulationShape shape, double initial, double maximum,
                        std::string unit = "ratio",
                        double smoothing_seconds = 0)
        : shape_(shape),
          parameters_({{depth_id, "depth", "Depth", std::move(unit),
                        0, maximum, initial}}), smoother_(smoothing_seconds)
    {
        if ((shape != ModulationShape::bipolar &&
             shape != ModulationShape::ratio &&
             shape != ModulationShape::attenuation) ||
            (shape == ModulationShape::ratio && maximum > 1) ||
            (shape == ModulationShape::attenuation && maximum > 0.5) ||
            maximum > std::numeric_limits<Sample>::max()) {
            throw std::invalid_argument("Invalid modulation depth");
        }
        (void)add_audio_input(1);
        (void)add_audio_output(1);
        (void)add_event_input();
    }

    [[nodiscard]]
    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index
    ) const noexcept override
    {
        return index.value == 0 ? parameters_.descriptors()
            : std::span<const ParameterDescriptor>{};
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
    {
        return true;
    }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        const auto events = context.event_input_count()
            ? context.event_input(EventInputIndex{0})
            : event::ConstEventBufferView{};
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() && events[cursor].frame_offset() <= i) {
                if (events[cursor].frame_offset() == i) {
                    if (parameters_.apply(events[cursor]) == ParameterUpdate::applied) {
                        initialize_smoother(events[cursor], depth_id,
                                            parameters_.value(0), smoother_);
                    }
                }
                ++cursor;
            }
            const double x = input(0, i);
            smoother_.set_target(parameters_.value(0));
            const double depth = smoother_.next();
            const double bias = shape_ == ModulationShape::ratio ? 1 :
                shape_ == ModulationShape::attenuation ? 1 - depth : 0;
            output(0, i) = std::isfinite(x)
                ? static_cast<Sample>(bias + depth * std::clamp(x, -1.0, 1.0))
                : 0;
        }
    }

private:
    const ModulationShape shape_;
    ParameterBank parameters_;
    ParameterSmoother smoother_;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_MODULATION_DEPTH_HPP
