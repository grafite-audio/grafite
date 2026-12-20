// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_OVERSAMPLED_LADDER_HPP
#define GRAFITE_DSP_OVERSAMPLED_LADDER_HPP

#include "grafite/dsp/nonlinear_ladder.hpp"
#include "grafite/dsp/oversampling_fir.hpp"

namespace grafite::dsp {

/// Fixed 2x/4x oversampled nonlinear ladder. Same parameter and CV
/// semantics as the native-rate nonlinear ladder, but a separate type:
/// the two symmetric FIRs contribute 64 host frames of group delay.
/// Smooth and clamp controls on the host timeline, delay them by the
/// input FIR's 32 host frames, then hold each tuple for all substeps.
/// No graph-wide automatic latency compensation or runtime rate switch.
class OversampledLadderNode final : public Node {
public:
    static constexpr auto cutoff_id = NonlinearLadderNode::cutoff_id;
    static constexpr auto resonance_id = NonlinearLadderNode::resonance_id;
    static constexpr auto drive_id = NonlinearLadderNode::drive_id;
    static constexpr unsigned latency_frames =
        detail::FixedOversamplingFir::latency_frames;

    explicit OversampledLadderNode(ChannelCount channels = 1,
                                   NonlinearLadderSpec config = {},
                                   double smoothing_seconds = 0,
                                   unsigned factor = 2)
        : fir_(factor),
          parameters_({{cutoff_id, "cutoff", "Cutoff", "Hz", 5, 20000,
                        config.cutoff},
                       {resonance_id, "resonance", "Resonance", "ratio", 0,
                        NonlinearLadderNode::maximum_resonance,
                        config.resonance},
                       {drive_id, "drive", "Drive", "ratio",
                        NonlinearLadderNode::minimum_drive,
                        NonlinearLadderNode::maximum_drive, config.drive}}),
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
        reset();
    }

    [[nodiscard]] unsigned factor() const noexcept { return fir_.factor(); }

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
        if (!std::isfinite(spec.sample_rate) || spec.sample_rate < 20 ||
            !std::isfinite(spec.sample_rate * fir_.factor()))
            throw std::invalid_argument("Invalid oversampled ladder rate");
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
        control_delay_.fill({clamp_cutoff(parameters_.value(0)),
            parameters_.value(1), parameters_.value(2)});
        control_head_ = 0;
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
            constexpr double max_octaves =
                NonlinearLadderNode::maximum_octaves;
            const double octaves = std::clamp(
                finite_or_zero(octave_cv(0, i)), -max_octaves, max_octaves);
            if (hz > 0 && octaves != 0) hz *= std::exp2(octaves);
            const Controls now{clamp_cutoff(hz), std::clamp(
                resonance_.next() + finite_or_zero(resonance_cv(0, i)),
                0.0, NonlinearLadderNode::maximum_resonance), drive_.next()};

            const Controls active = control_delay_[control_head_];
            control_delay_[control_head_] = now;
            if (++control_head_ == control_delay_.size()) control_head_ = 0;
            if (active.cutoff != last_cutoff_) coefficients(active.cutoff);
            const double feedback = active.resonance * G4_;

            for (ChannelCount ch = 0; ch < output.channels(); ++ch) {
                auto& s = states_[ch];
                const double x = input(ch, i);
                if (!std::isfinite(x)) {
                    s = {};
                    output(ch, i) = 0;
                    continue;
                }
                fir_.push_input(s.fir, x);
                double y = 0;
                for (unsigned p = 0; p < fir_.factor(); ++p) {
                    const double v = detail::nonlinear_ladder_sample(
                        s.ladder, fir_.interpolate(s.fir, p), active.drive,
                        active.resonance, G_, B_, feedback);
                    fir_.push_output(s.fir, v);
                    if (p == 0) y = fir_.decimate(s.fir);
                }
                if (!std::isfinite(y) ||
                    std::abs(y) > std::numeric_limits<Sample>::max()) {
                    s = {};
                    y = 0;
                }
                output(ch, i) = static_cast<Sample>(y);
            }
        }
    }

private:
    struct Controls { double cutoff, resonance, drive; };
    struct State {
        detail::FixedOversamplingFir::Channel fir;
        std::array<double, 4> ladder{};
    };

    static double finite_or_zero(double x) noexcept
    {
        return std::isfinite(x) ? x : 0;
    }

    [[nodiscard]] double clamp_cutoff(double hz) const noexcept
    {
        // Restrict to the external (not the oversampled) Nyquist range.
        return std::clamp(hz, 5.0, std::min(20000.0, 0.45 * rate_));
    }

    void coefficients(double cutoff) noexcept
    {
        const double g = std::tan(std::numbers::pi_v<double> *
                                  (cutoff / (rate_ * fir_.factor())));
        G_ = g / (1 + g);
        B_ = 1 - G_;
        const double square = G_ * G_;
        G4_ = square * square;
        last_cutoff_ = cutoff;
    }

    const detail::FixedOversamplingFir fir_;
    ParameterBank parameters_;
    std::vector<State> states_;
    ParameterSmoother cutoff_, resonance_, drive_;
    std::array<Controls, detail::FixedOversamplingFir::input_delay_frames>
        control_delay_{};
    std::size_t control_head_ = 0;
    double rate_ = 48000;
    double last_cutoff_ = -1;
    double G_ = 0, B_ = 1, G4_ = 0;
};

} // namespace grafite::dsp

#endif // GRAFITE_DSP_OVERSAMPLED_LADDER_HPP
