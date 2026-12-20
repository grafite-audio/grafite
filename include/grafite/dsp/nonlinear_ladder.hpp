// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_NONLINEAR_LADDER_HPP
#define GRAFITE_DSP_NONLINEAR_LADDER_HPP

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

namespace detail {

// Smooth odd saturation with unit slope at zero and limits +/-1.
// The caller supplies finite values derived from Sample input, bounded
// drive and bounded stage states; squaring these values is safe in double.
inline double ladder_saturate(double z) noexcept
{
    return z / std::sqrt(1 + z * z);
}

// Solve u = S(p - a*u), a >= 0. The root is unique in [-1,1]:
// F'(u) = 1 + a*S'(p-a*u) >= 1. Maintain a bracket even if Newton
// proposes an unsuitable step. At most 8 Newton and 40 bisection
// evaluations; neither an open-ended iteration nor a previous-sample
// feedback approximation. For the public coefficient range a <= 6,
// the final bisection bracket bounds absolute root error below 2e-12.
inline double solve_nonlinear_ladder_input(double p, double a) noexcept
{
    if (a == 0) return ladder_saturate(p);
    constexpr double tolerance = 1e-12;
    double lo = -1, hi = 1;
    double u = ladder_saturate(p / (1 + a));
    for (unsigned i = 0; i < 8; ++i) {
        const double z = p - a * u;
        const double inv = 1 / std::sqrt(1 + z * z);
        const double f = u - z * inv;
        if (std::abs(f) <= tolerance) return u;
        if (f < 0) lo = u;
        else hi = u;
        const double next = u - f / (1 + a * inv * inv * inv);
        u = lo < next && next < hi ? next : (lo + hi) * 0.5;
    }
    for (unsigned i = 0; i < 40; ++i) {
        u = (lo + hi) * 0.5;
        const double f = u - ladder_saturate(p - a * u);
        if (std::abs(f) <= tolerance) return u;
        if (f < 0) lo = u;
        else hi = u;
    }
    return (lo + hi) * 0.5;
}

// Shared channel kernel. The input is finite, including interpolated
// double samples derived from finite binary32 audio. Coefficients and
// parameters are validated by the owning node. The solver and stage
// update order are identical at native and oversampled rates.
inline double nonlinear_ladder_sample(std::array<double, 4>& s,
                                      double x, double drive, double k,
                                      double G, double B,
                                      double feedback) noexcept
{
    // The four stages are linear for a given u, so only
    // the input/feedback junction requires a scalar solve.
    // u = S(drive*x - k*(G^4*u + memory)).
    double p = drive * x;
    if (k != 0) {
        const double memory =
            B * (((s[0] * G + s[1]) * G + s[2]) * G + s[3]);
        p -= k * memory;
    }
    double y = detail::solve_nonlinear_ladder_input(p, feedback);

    bool valid = true;
    for (auto& state : s) {
        y = G * y + B * state;
        state = 2 * y - state;
        valid = valid && std::isfinite(state);
        if (std::abs(state) < 1e-30) state = 0;
    }
    if (!valid || !std::isfinite(y) ||
        std::abs(y) > std::numeric_limits<Sample>::max()) {
        s = {};
        y = 0;
    }
    return y;
}

} // namespace detail

struct NonlinearLadderSpec {
    double cutoff = 1000;
    double resonance = 0;
    double drive = 1;
};

/// Four-pole TPT low-pass with an instantaneous soft-saturating
/// input/feedback junction. Not a transistor-level circuit model.
/// Audio inputs: signal (N channels), additive cutoff Hz, additive
/// resonance coefficient, cutoff octaves (all CV mono).
/// Drive multiplies external input only; the feedback threshold is
/// independent of drive in the small-signal limit. No implicit seed,
/// output clipping, gain compensation or oversampling.
class NonlinearLadderNode final : public Node {
public:
    static constexpr ParameterId cutoff_id{1};
    static constexpr ParameterId resonance_id{2};
    static constexpr ParameterId drive_id{3};
    static constexpr double maximum_resonance = 6;
    static constexpr double minimum_drive = 0.25;
    static constexpr double maximum_drive = 8;
    static constexpr double maximum_octaves = 16;

    explicit NonlinearLadderNode(ChannelCount channels = 1,
                              NonlinearLadderSpec config = {},
                              double smoothing_seconds = 0)
        : parameters_({{cutoff_id, "cutoff", "Cutoff", "Hz", 5, 20000,
                        config.cutoff},
                       {resonance_id, "resonance", "Resonance", "ratio",
                        0, maximum_resonance, config.resonance},
                       {drive_id, "drive", "Drive", "ratio",
                        minimum_drive, maximum_drive, config.drive}}),
          states_(channels), cutoff_(smoothing_seconds),
          resonance_(smoothing_seconds), drive_(smoothing_seconds)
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
        drive_.prepare(rate_);
        reset();
    }

    void reset() noexcept override
    {
        parameters_.reset();
        cutoff_.reset(parameters_.value(0));
        resonance_.reset(parameters_.value(1));
        drive_.reset(parameters_.value(2));
        std::fill(states_.begin(), states_.end(), State{});
        last_cutoff_ = -1;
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
                    initialize_smoother(e, drive_id,
                                        parameters_.value(2), drive_);
                }
            }
            cutoff_.set_target(parameters_.value(0));
            resonance_.set_target(parameters_.value(1));
            drive_.set_target(parameters_.value(2));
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
            const double drive = drive_.next();
            if (cutoff != last_cutoff_) coefficients(cutoff);
            const double feedback = k * G4_;

            for (ChannelCount ch = 0; ch < output.channels(); ++ch) {
                auto& s = states_[ch];
                const double x = input(ch, i);
                if (!std::isfinite(x)) {
                    s = {};
                    output(ch, i) = 0;
                    continue;
                }

                const double y = detail::nonlinear_ladder_sample(
                    s, x, drive, k, G_, B_, feedback);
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

    void coefficients(double cutoff) noexcept
    {
        const double g = std::tan(std::numbers::pi_v<double> *
                                  (cutoff / rate_));
        G_ = g / (1 + g);
        B_ = 1 - G_;
        const double square = G_ * G_;
        G4_ = square * square;
        last_cutoff_ = cutoff;
    }

    ParameterBank parameters_;
    std::vector<State> states_;
    ParameterSmoother cutoff_, resonance_, drive_;
    double rate_ = 48000;
    double last_cutoff_ = -1;
    double G_ = 0, B_ = 1, G4_ = 0;
};

} // namespace grafite::dsp

#endif // GRAFITE_DSP_NONLINEAR_LADDER_HPP
