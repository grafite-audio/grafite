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

#ifndef GRAFITE_DSP_ENVELOPE_HPP
#define GRAFITE_DSP_ENVELOPE_HPP

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

#include "grafite/core/node.hpp"

namespace grafite::dsp {

struct AdsrSpec {
    double attack = 0.01;
    double decay = 0.10;
    double sustain = 0.7;
    double release = 0.15;
};

/// Linear ADSR-controlled amplifier. Audio input 0 (N channels), gate
/// input 1 (mono, positive = on), amplitude input 2 (mono, ratio 0..1).
/// Audio output 0 (N channels). Gate edges take effect at their sample:
/// rising attacks from current level, falling releases from current level.
/// Nonzero segment of N samples reaches target on its Nth sample; zero
/// segments collapse immediately when entered. Consecutive positive
/// gates do not retrigger. Amplitude input scales the envelope per sample.
/// Nonfinite gate is off; invalid amplitude is treated as zero.
/// Times in seconds are rounded to the nearest sample at prepare().
class EnvelopeNode final : public Node {
public:
    explicit EnvelopeNode(ChannelCount channels = 1, AdsrSpec spec = {})
        : spec_(spec)
    {
        if (!channels || !valid_time(spec.attack) ||
            !valid_time(spec.decay) || !valid_time(spec.release) ||
            !std::isfinite(spec.sustain) ||
            spec.sustain < 0 || spec.sustain > 1) {
            throw std::invalid_argument("Invalid ADSR configuration");
        }
        (void)add_audio_input(channels);
        (void)add_audio_input(1);
        (void)add_audio_input(1);
        (void)add_audio_output(channels);
    }

    void prepare(const ProcessSpec& spec) override
    {
        if (!std::isfinite(spec.sample_rate) || spec.sample_rate <= 0) {
            throw std::invalid_argument("Invalid ADSR sample rate");
        }
        attack_ = samples(spec_.attack, spec.sample_rate);
        decay_ = samples(spec_.decay, spec.sample_rate);
        release_ = samples(spec_.release, spec.sample_rate);
        reset();
    }

    void reset() noexcept override
    {
        stage_ = Stage::idle;
        level_ = target_ = step_ = 0;
        remaining_ = 0;
        gate_ = false;
    }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(AudioInputIndex{0});
        const auto gate = context.audio_input(AudioInputIndex{1});
        const auto amplitude = context.audio_input(AudioInputIndex{2});
        auto output = context.audio_output(AudioOutputIndex{0});
        for (FrameCount i = 0; i < context.frames(); ++i) {
            const bool on = std::isfinite(gate(0, i)) && gate(0, i) > 0;
            if (on != gate_) {
                gate_ = on;
                if (on) {
                    begin(Stage::attack, 1.0, attack_);
                } else {
                    begin(Stage::release, 0.0, release_);
                }
            }
            advance();
            const auto a = amplitude(0, i);
            const auto gain = static_cast<Sample>(level_) *
                (std::isfinite(a) && a >= 0 && a <= 1 ? a : 0);
            for (ChannelCount ch = 0; ch < output.channels(); ++ch) {
                output(ch, i) = input(ch, i) * gain;
            }
        }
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

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_ENVELOPE_HPP
