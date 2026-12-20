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

#ifndef GRAFITE_DSP_ADSR_HPP
#define GRAFITE_DSP_ADSR_HPP

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

#include "grafite/control/parameter_bank.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

struct AdsrSpec {
    double attack = 0.01;
    double decay = 0.10;
    double sustain = 0.7;
    double release = 0.15;
};

// A shared sampled release policy uses exact codes; invalid values
// are neutral, including an unconnected (zero) input.
enum class ReleaseMode { independent, off, decay };

inline constexpr double short_release_seconds = 0.005;

inline ReleaseMode release_mode_from_sample(Sample value) noexcept
{
    return value == 1 ? ReleaseMode::off :
        value == 2 ? ReleaseMode::decay : ReleaseMode::independent;
}

/// Mono source of a sample-accurate discrete release policy. One
/// event can drive any number of compatible envelope consumers.
class ReleaseModeNode final : public Node {
public:
    static constexpr ParameterId mode_id{1};

    explicit ReleaseModeNode(double mode = 0)
        : parameters_({{mode_id, "mode", "Release mode", "", 0, 2, mode,
                        {{0, "independent"}, {1, "off"}, {2, "decay"}}}})
    {
        (void)add_audio_output(1);
        (void)add_event_input();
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

    void prepare(const ProcessSpec&) override { reset(); }
    void reset() noexcept override { parameters_.reset(); }
    [[nodiscard]] bool supports_realtime_reset() const noexcept override
    { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        auto output = context.audio_output(AudioOutputIndex{0});
        const auto events = context.event_input(EventInputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() && events[cursor].frame_offset() <= i) {
                if (events[cursor].frame_offset() == i)
                    (void)parameters_.apply(events[cursor]);
                ++cursor;
            }
            output(0, i) = static_cast<Sample>(parameters_.value(0));
        }
    }

private:
    ParameterBank parameters_;
};

/// Shared sample-domain ADSR state; used only by the processing owner.
class AdsrState {
public:
    explicit AdsrState(AdsrSpec spec = {})
        : spec_(spec)
    {
        if (!valid_time(spec.attack) ||
            !valid_time(spec.decay) || !valid_time(spec.release) ||
            !std::isfinite(spec.sustain) ||
            spec.sustain < 0 || spec.sustain > 1) {
            throw std::invalid_argument("Invalid ADSR configuration");
        }
    }

    void prepare(const ProcessSpec& spec)
    {
        if (!std::isfinite(spec.sample_rate) || spec.sample_rate <= 0) {
            throw std::invalid_argument("Invalid ADSR sample rate");
        }
        attack_ = samples(spec_.attack, spec.sample_rate);
        decay_ = samples(spec_.decay, spec.sample_rate);
        release_ = samples(spec_.release, spec.sample_rate);
        short_release_ = samples(short_release_seconds, spec.sample_rate);
        rate_ = spec.sample_rate;
        reset();
    }

    void reset() noexcept
    {
        stage_ = Stage::idle;
        level_ = target_ = step_ = 0;
        remaining_ = 0;
        gate_ = false;
    }

private:
    friend class AdsrNode;

    /// Set future stage settings without resetting or retiming an active ramp.
    /// The caller validates representable durations at prepare().
    void configure(AdsrSpec spec) noexcept
    {
        spec_ = spec;
        attack_ = static_cast<std::uint64_t>(std::round(
            static_cast<long double>(spec.attack) * rate_));
        decay_ = static_cast<std::uint64_t>(std::round(
            static_cast<long double>(spec.decay) * rate_));
        release_ = static_cast<std::uint64_t>(std::round(
            static_cast<long double>(spec.release) * rate_));
    }

public:
    /// True after the final release sample, even before the next advance.
    /// Zero sustain with a positive gate is not idle.
    [[nodiscard]] bool idle() const noexcept
    {
        return stage_ == Stage::idle ||
            (stage_ == Stage::release && remaining_ == 0);
    }

    [[nodiscard]] Sample next(Sample gate, bool retrigger = false,
                              ReleaseMode mode = ReleaseMode::independent) noexcept
    {
        const bool on = std::isfinite(gate) && gate > 0;
        if (on != gate_ || (on && retrigger)) {
            gate_ = on;
            if (on) {
                begin(Stage::attack, 1.0, attack_);
            } else {
                // Latch the policy and duration on the falling edge;
                // subsequent control changes never retime an active ramp.
                const auto frames = mode == ReleaseMode::off ? short_release_ :
                    mode == ReleaseMode::decay ? decay_ : release_;
                begin(Stage::release, 0.0, frames);
            }
        }
        advance();
        return static_cast<Sample>(level_);
    }

private:
    enum class Stage { idle, attack, decay, sustain, release };

    static bool valid_time(double seconds) noexcept
    {
        return std::isfinite(seconds) && seconds >= 0;
    }

    static std::uint64_t samples(double seconds, double rate)
    {
        const auto count = std::round(
            static_cast<long double>(seconds) * rate);
        if (!std::isfinite(count) || count >= std::ldexp(1.0L, 53)) {
            throw std::invalid_argument("ADSR duration is too large");
        }
        return static_cast<std::uint64_t>(count);
    }

    void begin(Stage stage, double target, std::uint64_t frames) noexcept
    {
        stage_ = stage;
        target_ = target;
        remaining_ = frames;
        step_ = frames ? (target - level_) / static_cast<double>(frames) : 0;
        if (!frames) {
            level_ = target_;
        }
    }

    void advance() noexcept
    {
        // At most attack -> decay -> sustain, or release -> idle.
        // Collapse zero-duration stages before stepping the active stage.
        while (!remaining_) {
            switch (stage_) {
            case Stage::attack:
                begin(Stage::decay, spec_.sustain, decay_);
                break;
            case Stage::decay:
                stage_ = Stage::sustain;
                level_ = spec_.sustain;
                return;
            case Stage::sustain:
                level_ = spec_.sustain;
                return;
            case Stage::release:
                stage_ = Stage::idle;
                return;
            default:
                return;
            }
        }
        --remaining_;
        level_ = remaining_ ? std::clamp(level_ + step_, 0.0, 1.0) : target_;
    }

    AdsrSpec spec_;
    double rate_ = 48000;
    std::uint64_t attack_ = 0, decay_ = 0, release_ = 0, remaining_ = 0;
    std::uint64_t short_release_ = 0;
    Stage stage_ = Stage::idle;
    double level_ = 0, target_ = 0, step_ = 0;
    bool gate_ = false;
};


/// Mono gate input and mono envelope output in [0,1].
/// Optional second mono input: positive finite kill resets before gate.
/// If gate is on at the same sample, attack starts from zero.
/// Opt-in third mono input: positive finite retrigger restarts attack
/// from the current level while gate is high, after kill handling.
/// Opt-in fourth mono input: sampled ReleaseMode code, latched at
/// gate fall. Off uses a fixed 5 ms anti-click release, decay uses
/// the current decay duration, independent uses the configured release.
/// Output 1 is mono completion (1 = idle, 0 = busy), after processing
/// the current sample. Existing output 0 is unchanged.
/// Event input 0: attack/decay/release in seconds, sustain as a ratio.
/// Durations and decay target latch on stage entry; sustain uses the
/// current setting once in sustain. Kill resets state, not parameters.
/// Explicit node reset restores defaults. No smoothing or ramp retiming.
class AdsrNode final : public Node {
public:
    static constexpr ParameterId attack_id{1}, decay_id{2},
        sustain_id{3}, release_id{4};

    explicit AdsrNode(AdsrSpec spec = {}, bool retrigger = false,
                      bool switchable_release = false)
        : state_(spec), parameters_(descriptors(spec)),
          retrigger_(retrigger || switchable_release),
          switchable_release_(switchable_release)
    {
        (void)add_audio_input(1);
        (void)add_audio_input(1);
        if (retrigger_) (void)add_audio_input(1);
        if (switchable_release_) (void)add_audio_input(1);
        (void)add_audio_output(1);
        (void)add_audio_output(1);
        (void)add_event_input();
    }

    static std::vector<ParameterDescriptor> descriptors(AdsrSpec spec)
    {
        return {
            {attack_id, "attack", "Attack", "s", 0,
             std::max(60.0, spec.attack), spec.attack},
            {decay_id, "decay", "Decay", "s", 0,
             std::max(60.0, spec.decay), spec.decay},
            {sustain_id, "sustain", "Sustain", "ratio", 0, 1, spec.sustain},
            {release_id, "release", "Release", "s", 0,
             std::max(60.0, spec.release), spec.release}
        };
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
        for (const auto& d : parameters_.descriptors()) {
            if (d.unit == "s" &&
                std::round(static_cast<long double>(d.maximum) *
                           spec.sample_rate) >= std::ldexp(1.0L, 53)) {
                throw std::invalid_argument("ADSR parameter range too large");
            }
        }
        // Reset before preparing so a previous patch cannot change defaults.
        parameters_.reset();
        state_ = AdsrState(current());
        state_.prepare(spec);
        prepared_ = true;
    }

    void reset() noexcept override
    {
        parameters_.reset();
        if (prepared_) state_.configure(current());
        state_.reset();
    }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto gate = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        const auto events = context.event_input_count()
            ? context.event_input(EventInputIndex{0})
            : event::ConstEventBufferView{};
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            bool changed = false;
            while (cursor < events.size() && events[cursor].frame_offset() <= i) {
                if (events[cursor].frame_offset() == i &&
                    parameters_.apply(events[cursor]) == ParameterUpdate::applied) {
                    changed = true;
                }
                ++cursor;
            }
            if (changed && prepared_) state_.configure(current());
            if (context.audio_input_count() > 1) {
                const auto kill = context.audio_input(AudioInputIndex{1})(0, i);
                if (std::isfinite(kill) && kill > 0) state_.reset();
            }
            bool trigger = false;
            if (retrigger_ && context.audio_input_count() > 2) {
                const auto signal = context.audio_input(AudioInputIndex{2})(0, i);
                trigger = std::isfinite(signal) && signal > 0;
            }
            const auto mode = switchable_release_ && context.audio_input_count() > 3
                ? release_mode_from_sample(context.audio_input(AudioInputIndex{3})(0, i))
                : ReleaseMode::independent;
            output(0, i) = state_.next(gate(0, i), trigger, mode);
            if (context.audio_output_count() > 1) {
                context.audio_output(AudioOutputIndex{1})(0, i) =
                    state_.idle() ? 1.0F : 0.0F;
            }
        }
    }

private:
    [[nodiscard]] AdsrSpec current() const noexcept
    {
        return {parameters_.value(0), parameters_.value(1),
                parameters_.value(2), parameters_.value(3)};
    }

    AdsrState state_;
    ParameterBank parameters_;
    const bool retrigger_;
    const bool switchable_release_;
    bool prepared_ = false;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_ADSR_HPP
