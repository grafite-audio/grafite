// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_LINEAR_LADDER_HPP
#define GRAFITE_DSP_LINEAR_LADDER_HPP

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <vector>

#include "grafite/control/parameter_smoother.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

struct LinearLadderSpec {
    double cutoff = 1000;
    double resonance = 0;
};

/// Four-pole linear low-pass ladder, trapezoidal one-pole stages and
/// analytically resolved instantaneous negative feedback.
/// Audio inputs: signal (N channels), additive cutoff Hz, additive
/// resonance (feedback coefficient), cutoff octaves (all CV mono).
/// No drive, saturation, gain compensation or self-oscillation.
/// The cutoff refers to the individual pole frequency, not the
/// overall -3 dB frequency. Stationary feedback is limited below 4.
class LinearLadderNode final : public Node {
public:
    static constexpr ParameterId cutoff_id{1};
    static constexpr ParameterId resonance_id{2};
    static constexpr double maximum_resonance = 3.8;
    static constexpr double maximum_octaves = 16;

    explicit LinearLadderNode(ChannelCount channels = 1,
                              LinearLadderSpec config = {},
                              double smoothing_seconds = 0)
        : parameters_({{cutoff_id, "cutoff", "Cutoff", "Hz", 5, 20000,
                        config.cutoff},
                       {resonance_id, "resonance", "Resonance", "ratio",
                        0, maximum_resonance, config.resonance}}),
          states_(channels), cutoff_(smoothing_seconds),
          resonance_(smoothing_seconds)
    {
        if (!channels)
            throw std::invalid_argument("Ladder requires an audio channel");
        (void)add_audio_input(channels);
        (void)add_audio_input(1);
        (void)add_audio_input(1);
        (void)add_audio_input(1);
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

    [[nodiscard]]
    std::optional<double> parameter_target(
        EventInputIndex index, ParameterId id
    ) const noexcept override
    {
        return index.value == 0 ? parameters_.target(id) : std::nullopt;
    }

    void prepare(const ProcessSpec& spec) override
    {
        if (!std::isfinite(spec.sample_rate) || spec.sample_rate < 20)
            throw std::invalid_argument("Invalid ladder sample rate");
        rate_ = spec.sample_rate;
        cutoff_.prepare(rate_);
        resonance_.prepare(rate_);
        reset();
    }

    void reset() noexcept override
    {
        parameters_.reset();
        cutoff_.reset(parameters_.value(0));
        resonance_.reset(parameters_.value(1));
        std::fill(states_.begin(), states_.end(), State{});
        last_cutoff_ = last_resonance_ = -1;
    }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(AudioInputIndex{0});
        const auto cutoff_cv = context.audio_input(AudioInputIndex{1});
        const auto resonance_cv = context.audio_input(AudioInputIndex{2});
        const auto octave_cv = context.audio_input(AudioInputIndex{3});
        const auto events = context.event_input(EventInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() &&
                   events[cursor].frame_offset() <= i) {
                const auto& e = events[cursor++];
                if (e.frame_offset() == i &&
                    parameters_.apply(e) == ParameterUpdate::applied) {
                    initialize_smoother(e, cutoff_id,
                                        parameters_.value(0), cutoff_);
                    initialize_smoother(e, resonance_id,
                                        parameters_.value(1), resonance_);
                }
            }
            cutoff_.set_target(parameters_.value(0));
            resonance_.set_target(parameters_.value(1));
            double hz = cutoff_.next() + finite_or_zero(cutoff_cv(0, i));
            const double octaves = std::clamp(
                finite_or_zero(octave_cv(0, i)),
                -maximum_octaves, maximum_octaves);
            if (hz > 0 && octaves != 0) hz *= std::exp2(octaves);
            const double cutoff = std::clamp(
                hz, 5.0, std::min(20000.0, 0.45 * rate_));
            const double k = std::clamp(
                resonance_.next() + finite_or_zero(resonance_cv(0, i)),
                0.0, maximum_resonance);
            if (cutoff != last_cutoff_ || k != last_resonance_)
                coefficients(cutoff, k);

            for (ChannelCount ch = 0; ch < output.channels(); ++ch) {
                auto& s = states_[ch];
                const double x = input(ch, i);
                if (!std::isfinite(x)) {
                    s = {};
                    output(ch, i) = 0;
                    continue;
                }

                // y4 = G^4*u + B*(G^3*s0 + G^2*s1 + G*s2 + s3)
                // u = x - k*y4; solve algebraically, with no delay.
                double y = x;
                if (k != 0) {
                    const double memory =
                        B_ * (((s[0] * G_ + s[1]) * G_ + s[2]) * G_ + s[3]);
                    y = (x - k * memory) * inverse_;
                }

                bool valid = true;
                for (auto& state : s) {
                    y = G_ * y + B_ * state;
                    state = 2 * y - state;
                    valid = valid && std::isfinite(state);
                    if (std::abs(state) < 1e-30) state = 0;
                }
                if (!valid || !std::isfinite(y) ||
                    std::abs(y) > std::numeric_limits<Sample>::max()) {
                    s = {};
                    y = 0;
                }
                output(ch, i) = static_cast<Sample>(y);
            }
        }
    }

private:
    using State = std::array<double, 4>;

    static double finite_or_zero(double x) noexcept
    {
        return std::isfinite(x) ? x : 0;
    }

    void coefficients(double cutoff, double k) noexcept
    {
        if (cutoff != last_cutoff_) {
            const double g = std::tan(std::numbers::pi_v<double> *
                                      (cutoff / rate_));
            G_ = g / (1 + g);
            B_ = 1 - G_;
            const double square = G_ * G_;
            G4_ = square * square;
            last_cutoff_ = cutoff;
        }
        inverse_ = 1 / (1 + k * G4_);
        last_resonance_ = k;
    }

    ParameterBank parameters_;
    std::vector<State> states_;
    ParameterSmoother cutoff_, resonance_;
    double rate_ = 48000;
    double last_cutoff_ = -1, last_resonance_ = -1;
    double G_ = 0, B_ = 1, G4_ = 0, inverse_ = 1;
};

} // namespace grafite::dsp

#endif // GRAFITE_DSP_LINEAR_LADDER_HPP
