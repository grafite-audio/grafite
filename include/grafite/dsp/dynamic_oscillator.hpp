// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_DSP_DYNAMIC_OSCILLATOR_HPP
#define GRAFITE_DSP_DYNAMIC_OSCILLATOR_HPP

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "grafite/control/parameter_bank.hpp"
#include "grafite/dsp/oscillator.hpp"

namespace grafite::dsp {

/// Stable public choice codes for grafite.dynamic_oscillator@1.0.
enum class DynamicWaveform : std::int32_t {
    sine = 0, triangle = 1, saw = 2, square = 3,
    reverse_saw = 4, wide_pulse = 5, narrow_pulse = 6, triangle_saw = 7
};

inline constexpr std::array<const char*, 8> dynamic_waveform_keys{
    "sine", "triangle", "saw", "square", "reverse_saw",
    "wide_pulse", "narrow_pulse", "triangle_saw"
};

inline DynamicWaveform dynamic_waveform_from_key(std::string_view key)
{
    for (std::size_t i = 0; i < dynamic_waveform_keys.size(); ++i)
        if (key == dynamic_waveform_keys[i])
            return static_cast<DynamicWaveform>(i);
    throw std::invalid_argument("Invalid dynamic oscillator waveform");
}

namespace detail {

inline double pulse_sample(double phase, double dt, double duty) noexcept
{
    const double edge = phase < duty ? phase + (1 - duty) : phase - duty;
    return (phase < duty ? 1.0 : -1.0) +
        blep(phase, dt) - blep(edge, dt);
}

inline double dynamic_oscillator_sample(DynamicWaveform waveform,
                                        double phase, double dt) noexcept
{
    switch (waveform) {
    case DynamicWaveform::sine:
        return oscillator_sample(Waveform::sine, phase, dt);
    case DynamicWaveform::triangle:
        return oscillator_sample(Waveform::triangle, phase, dt);
    case DynamicWaveform::saw:
        return oscillator_sample(Waveform::saw, phase, dt);
    case DynamicWaveform::square:
        return oscillator_sample(Waveform::square, phase, dt);
    case DynamicWaveform::reverse_saw:
        return -oscillator_sample(Waveform::saw, phase, dt);
    case DynamicWaveform::wide_pulse:
        return pulse_sample(phase, dt, 0.25);
    case DynamicWaveform::narrow_pulse:
        return pulse_sample(phase, dt, 0.125);
    case DynamicWaveform::triangle_saw:
        return 0.5 * (oscillator_sample(Waveform::triangle, phase, dt) +
                      oscillator_sample(Waveform::saw, phase, dt));
    }
    return 0;
}

}  // namespace detail

/// Shared-phase oscillator with sample-accurate discrete waveform control.
/// Ordinary changes crossfade from the current mix of shapes; repeated
/// targets do not restart a fade. Initialization restores immediately.
/// Invalid frequency silences and freezes phase, but control time advances.
class DynamicOscillatorNode final : public Node {
public:
    static constexpr ParameterId waveform_id{1};
    static constexpr double default_transition_seconds = 0.005;

    explicit DynamicOscillatorNode(
        ChannelCount channels = 1,
        DynamicWaveform waveform = DynamicWaveform::sine,
        double transition_seconds = default_transition_seconds)
        : parameters_({descriptor(waveform)}),
          transition_seconds_(transition_seconds)
    {
        if (!channels)
            throw std::invalid_argument("Oscillator needs an output channel");
        if (!std::isfinite(transition_seconds) ||
            transition_seconds < 0 || transition_seconds > 1)
            throw std::invalid_argument("Invalid waveform transition duration");
        (void)add_audio_input(1);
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
        const double count = std::ceil(transition_seconds_ * spec.sample_rate);
        if (!std::isfinite(spec.sample_rate) || spec.sample_rate <= 0 ||
            !std::isfinite(count) ||
            count >= static_cast<double>(std::numeric_limits<FrameCount>::max()))
            throw std::invalid_argument("Invalid oscillator sample rate");
        sample_rate_ = spec.sample_rate;
        length_ = static_cast<FrameCount>(count);
        reset();
    }

    void reset() noexcept override
    {
        parameters_.reset();
        phase_ = 0;
        select_immediately(static_cast<std::size_t>(parameters_.value(0)));
    }

    [[nodiscard]] bool supports_realtime_reset() const noexcept override
    { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto frequency = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        const auto events = context.event_input(EventInputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            const auto before = cursor;
            while (cursor < events.size() && events[cursor].frame_offset() <= i) {
                if (events[cursor].frame_offset() == i)
                    apply(events[cursor]);
                ++cursor;
            }
            // Coalesce ordinary same-offset changes before retargeting.
            // In particular A -> B -> A cannot restart an in-flight fade to A.
            if (cursor != before)
                retarget(static_cast<std::size_t>(parameters_.value(0)));
            advance_transition();
            const double hz = frequency(0, i);
            Sample value = 0;
            if (std::isfinite(hz) && hz >= 0 && hz <= sample_rate_ * 0.5) {
                const double dt = hz / sample_rate_;
                double mixed = 0;
                if (!remaining_) {
                    mixed = evaluate(target_, dt);
                } else {
                    for (std::size_t k = 0; k < weights_.size(); ++k)
                        if (weights_[k] != 0)
                            mixed += weights_[k] * evaluate(k, dt);
                }
                value = static_cast<Sample>(mixed);
                phase_ += dt;
                if (phase_ >= 1.0) phase_ -= 1.0;
            }
            for (ChannelCount ch = 0; ch < output.channels(); ++ch)
                output(ch, i) = value;
        }
    }

private:
    using Weights = std::array<double, dynamic_waveform_keys.size()>;

    static ParameterDescriptor descriptor(DynamicWaveform waveform)
    {
        ParameterDescriptor d{waveform_id, "waveform", "Waveform", "",
            0, static_cast<double>(dynamic_waveform_keys.size() - 1),
            static_cast<double>(waveform)};
        for (std::size_t i = 0; i < dynamic_waveform_keys.size(); ++i)
            d.choices.push_back({static_cast<std::int32_t>(i),
                                 dynamic_waveform_keys[i]});
        return d;
    }

    double evaluate(std::size_t index, double dt) const noexcept
    {
        return detail::dynamic_oscillator_sample(
            static_cast<DynamicWaveform>(index), phase_, dt);
    }

    void select_immediately(std::size_t index) noexcept
    {
        target_ = index;
        weights_.fill(0);
        weights_[target_] = 1;
        start_ = weights_;
        remaining_ = 0;
    }

    void apply(const event::Event& event) noexcept
    {
        if (parameters_.apply(event) != ParameterUpdate::applied) return;
        const auto change = event::ParameterEvent::decode(event);
        if (change && change->initialize)
            select_immediately(static_cast<std::size_t>(parameters_.value(0)));
    }

    void retarget(std::size_t next) noexcept
    {
        if (next == target_) return;
        if (!length_) select_immediately(next);
        else {
            start_ = weights_;
            target_ = next;
            remaining_ = length_;
        }
    }

    void advance_transition() noexcept
    {
        if (!remaining_) return;
        if (--remaining_ == 0) {
            select_immediately(target_);
            return;
        }
        const double t = static_cast<double>(length_ - remaining_) /
                         static_cast<double>(length_);
        for (std::size_t k = 0; k < weights_.size(); ++k)
            weights_[k] = std::lerp(start_[k], k == target_ ? 1.0 : 0.0, t);
    }

    ParameterBank parameters_;
    const double transition_seconds_;
    double sample_rate_ = 48000, phase_ = 0;
    FrameCount length_ = 0, remaining_ = 0;
    std::size_t target_ = 0;
    Weights weights_{}, start_{};
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_DYNAMIC_OSCILLATOR_HPP
