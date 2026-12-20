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

#ifndef GRAFITE_DSP_STATE_VARIABLE_FILTER_HPP
#define GRAFITE_DSP_STATE_VARIABLE_FILTER_HPP

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <vector>

#include "grafite/control/parameter_smoother.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

enum class FilterMode { lowpass, highpass, bandpass, notch };

struct SvfSpec {
    FilterMode mode = FilterMode::lowpass;
    double cutoff = 1000;
    double q = 0.7071067811865476;
};

/// Multichannel topology-preserving-transform state variable filter.
/// Audio input 0: signal; inputs 1 and 2: mono additive cutoff (Hz) and
/// Q modulation. The opt-in variant adds input 3: cutoff octave CV.
/// Unconnected modulation ports supply zero in a graph.
/// Event input 0: base cutoff and Q parameter changes at sample offsets.
/// Clamp effective cutoff to [5, min(20000, 0.45*sample_rate)] Hz and
/// Q to [0.1, 10]. Ignore nonfinite modulation; invalid base events
/// leave the previous base values unchanged. Mode is setup-only.
/// Bandpass is the unnormalized integrator output (gain Q at cutoff).
/// Optional smoothing of base controls, not modulation CV.
/// No clipping, saturation or automatic gain compensation.
/// Per-channel state is allocated at construction; coefficients are
/// updated only when effective controls change, with no state reset.
class StateVariableFilterNode final : public Node {
public:
    static constexpr ParameterId cutoff_id{1};
    static constexpr ParameterId q_id{2};
    static constexpr double maximum_octaves = 16;

    explicit StateVariableFilterNode(ChannelCount channels = 1,
                                     SvfSpec config = {},
                                     double smoothing_seconds = 0,
                                     bool octave_modulation = false)
        : mode_(config.mode), octave_modulation_(octave_modulation),
          parameters_({{cutoff_id, "cutoff", "Cutoff", "Hz", 5, 20000,
                        config.cutoff},
                       {q_id, "q", "Q", "ratio", 0.1, 10, config.q}}),
          states_(channels), cutoff_(smoothing_seconds), q_(smoothing_seconds)
    {
        if (!channels) {
            throw std::invalid_argument("Filter requires an audio channel");
        }
        switch (mode_) {
        case FilterMode::lowpass: case FilterMode::highpass:
        case FilterMode::bandpass: case FilterMode::notch: break;
        default: throw std::invalid_argument("Invalid filter mode");
        }
        (void)add_audio_input(channels);
        (void)add_audio_input(1);
        (void)add_audio_input(1);
        if (octave_modulation_) (void)add_audio_input(1);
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

    [[nodiscard]] std::optional<double> parameter_target(
        EventInputIndex index, ParameterId id) const noexcept override
    {
        return index.value == 0 ? parameters_.target(id) : std::nullopt;
    }

    void prepare(const ProcessSpec& spec) override
    {
        if (!std::isfinite(spec.sample_rate) || spec.sample_rate < 20) {
            throw std::invalid_argument("Invalid SVF sample rate");
        }
        rate_ = spec.sample_rate;
        cutoff_.prepare(rate_);
        q_.prepare(rate_);
        reset();
    }

    void reset() noexcept override
    {
        parameters_.reset();
        cutoff_.reset(parameters_.value(0));
        q_.reset(parameters_.value(1));
        std::fill(states_.begin(), states_.end(), State{});
        last_cutoff_ = last_q_ = -1;
    }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(AudioInputIndex{0});
        const auto cutoff_cv = context.audio_input(AudioInputIndex{1});
        const auto q_cv = context.audio_input(AudioInputIndex{2});
        const auto octave_cv = octave_modulation_ ?
            context.audio_input(AudioInputIndex{3}) : ConstAudioBufferView{};
        const auto events = context.event_input(EventInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() &&
                   events[cursor].frame_offset() <= i) {
                if (events[cursor].frame_offset() == i) {
                    if (parameters_.apply(events[cursor]) == ParameterUpdate::applied) {
                        initialize_smoother(events[cursor], cutoff_id,
                                            parameters_.value(0), cutoff_);
                        initialize_smoother(events[cursor], q_id,
                                            parameters_.value(1), q_);
                    }
                }
                ++cursor;
            }
            cutoff_.set_target(parameters_.value(0));
            q_.set_target(parameters_.value(1));
            double hz = cutoff_.next() + finite_or_zero(cutoff_cv(0, i));
            if (octave_modulation_ && hz > 0) {
                const double octaves = std::clamp(
                    finite_or_zero(octave_cv(0, i)),
                    -maximum_octaves, maximum_octaves);
                if (octaves != 0) hz *= std::exp2(octaves);
            }
            const double cutoff = std::clamp(
                hz, 5.0, std::min(20000.0, 0.45 * rate_));
            const double q = std::clamp(
                q_.next() + finite_or_zero(q_cv(0, i)),
                0.1, 10.0);
            if (cutoff != last_cutoff_ || q != last_q_) {
                coefficients(cutoff, q);
            }
            for (ChannelCount ch = 0; ch < output.channels(); ++ch) {
                auto& s = states_[ch];
                const double x = input(ch, i);
                if (!std::isfinite(x)) {
                    s = {};
                    output(ch, i) = 0;
                    continue;
                }
                const double v3 = x - s.ic2;
                const double bp = a1_ * s.ic1 + a2_ * v3;
                const double lp = s.ic2 + a2_ * s.ic1 + a3_ * v3;
                const double hp = x - k_ * bp - lp;
                s.ic1 = 2 * bp - s.ic1;
                s.ic2 = 2 * lp - s.ic2;
                double y = 0;
                switch (mode_) {
                case FilterMode::lowpass: y = lp; break;
                case FilterMode::highpass: y = hp; break;
                case FilterMode::bandpass: y = bp; break;
                case FilterMode::notch: y = lp + hp; break;
                }
                if (!std::isfinite(y) || !std::isfinite(s.ic1) ||
                    !std::isfinite(s.ic2) ||
                    std::abs(y) > std::numeric_limits<Sample>::max()) {
                    s = {};
                    y = 0;
                }
                // Suppress subnormal/inaudible state tails per sample.
                if (std::abs(s.ic1) < 1e-30) s.ic1 = 0;
                if (std::abs(s.ic2) < 1e-30) s.ic2 = 0;
                output(ch, i) = static_cast<Sample>(y);
            }
        }
    }

private:
    struct State { double ic1 = 0, ic2 = 0; };

    static double finite_or_zero(double x) noexcept
    {
        return std::isfinite(x) ? x : 0;
    }

    void coefficients(double cutoff, double q) noexcept
    {
        const double g = std::tan(std::numbers::pi_v<double> *
                                  (cutoff / rate_));
        k_ = 1 / q;
        a1_ = 1 / (1 + g * (g + k_));
        a2_ = g * a1_;
        a3_ = g * a2_;
        last_cutoff_ = cutoff;
        last_q_ = q;
    }

    const FilterMode mode_;
    const bool octave_modulation_;
    ParameterBank parameters_;
    std::vector<State> states_;
    ParameterSmoother cutoff_, q_;
    double rate_ = 48000;
    double last_cutoff_ = -1, last_q_ = -1;
    double k_ = 0, a1_ = 0, a2_ = 0, a3_ = 0;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_STATE_VARIABLE_FILTER_HPP
