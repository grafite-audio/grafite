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

#include "grafite/core/node.hpp"

namespace grafite::dsp {

struct AdsrSpec {
    double attack = 0.01;
    double decay = 0.10;
    double sustain = 0.7;
    double release = 0.15;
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
        reset();
    }

    void reset() noexcept
    {
        stage_ = Stage::idle;
        level_ = target_ = step_ = 0;
        remaining_ = 0;
        gate_ = false;
    }

    /// True after the final release sample, even before the next advance.
    /// Zero sustain with a positive gate is not idle.
    [[nodiscard]] bool idle() const noexcept
    {
        return stage_ == Stage::idle ||
            (stage_ == Stage::release && remaining_ == 0);
    }

    [[nodiscard]] Sample next(Sample gate) noexcept
    {
        const bool on = std::isfinite(gate) && gate > 0;
        if (on != gate_) {
            gate_ = on;
            if (on) {
                begin(Stage::attack, 1.0, attack_);
            } else {
                begin(Stage::release, 0.0, release_);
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

    const AdsrSpec spec_;
    std::uint64_t attack_ = 0, decay_ = 0, release_ = 0, remaining_ = 0;
    Stage stage_ = Stage::idle;
    double level_ = 0, target_ = 0, step_ = 0;
    bool gate_ = false;
};


/// Mono gate input and mono envelope output in [0,1].
/// Optional second mono input: positive finite kill resets before gate.
/// If gate is on at the same sample, attack starts from zero.
/// Output 1 is mono completion (1 = idle, 0 = busy), after processing
/// the current sample. Existing output 0 is unchanged.
/// Same stage, duration and retrigger semantics as EnvelopeNode.
class AdsrNode final : public Node {
public:
    explicit AdsrNode(AdsrSpec spec = {}) : state_(spec)
    {
        (void)add_audio_input(1);
        (void)add_audio_input(1);
        (void)add_audio_output(1);
        (void)add_audio_output(1);
    }

    void prepare(const ProcessSpec& spec) override { state_.prepare(spec); }
    void reset() noexcept override { state_.reset(); }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto gate = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        for (FrameCount i = 0; i < context.frames(); ++i) {
            if (context.audio_input_count() > 1) {
                const auto kill = context.audio_input(AudioInputIndex{1})(0, i);
                if (std::isfinite(kill) && kill > 0) state_.reset();
            }
            output(0, i) = state_.next(gate(0, i));
            if (context.audio_output_count() > 1) {
                context.audio_output(AudioOutputIndex{1})(0, i) =
                    state_.idle() ? 1.0F : 0.0F;
            }
        }
    }

private:
    AdsrState state_;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_ADSR_HPP
