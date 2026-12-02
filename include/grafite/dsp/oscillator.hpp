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

#ifndef GRAFITE_DSP_OSCILLATOR_HPP
#define GRAFITE_DSP_OSCILLATOR_HPP

#include <cmath>
#include <numbers>
#include <stdexcept>

#include "grafite/core/node.hpp"

namespace grafite::dsp {

enum class Waveform { sine, triangle, saw, square };

/// Phase-continuous oscillator with setup-selected waveform. Mono frequency input in Hz; identical
/// output in each requested channel. Phase starts at zero and advances
/// after rendering each sample. Nonfinite, negative and above-Nyquist
/// frequencies produce silence and freeze phase; zero freezes phase.
/// PolyBLEP (saw/square) and PolyBLAMP (triangle) reduce aliasing;
/// they are approximate corrections, particularly under rapid modulation.
/// No implicit tuning, modulation smoothing or phase reset on note changes.
class OscillatorNode final : public Node {
public:
    explicit OscillatorNode(ChannelCount channels = 1,
                            Waveform waveform = Waveform::sine)
        : waveform_(waveform)
    {
        if (!channels) {
            throw std::invalid_argument("Oscillator needs an output channel");
        }
        switch (waveform_) {
        case Waveform::sine: case Waveform::triangle:
        case Waveform::saw: case Waveform::square: break;
        default: throw std::invalid_argument("Invalid oscillator waveform");
        }
        (void)add_audio_input(1);
        (void)add_audio_output(channels);
    }

    void prepare(const ProcessSpec& spec) override
    {
        if (!std::isfinite(spec.sample_rate) || spec.sample_rate <= 0) {
            throw std::invalid_argument("Invalid oscillator sample rate");
        }
        sample_rate_ = spec.sample_rate;
        reset();
    }

    void reset() noexcept override { phase_ = 0; }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto frequency = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        for (FrameCount i = 0; i < context.frames(); ++i) {
            const double hz = frequency(0, i);
            Sample value = 0;
            if (std::isfinite(hz) && hz >= 0 && hz <= sample_rate_ * 0.5) {
                const double dt = hz / sample_rate_;
                value = static_cast<Sample>(sample(dt));
                phase_ += dt;
                if (phase_ >= 1.0) {
                    phase_ -= 1.0;
                }
            }
            for (ChannelCount ch = 0; ch < output.channels(); ++ch) {
                output(ch, i) = value;
            }
        }
    }

private:
    // Polynomial correction to a unit-normalized discontinuity.
    static double blep(double p, double dt) noexcept
    {
        if (dt <= 0) return 0;
        if (p < dt) {
            const double x = 1 - p / dt;
            return -x * x;
        }
        if (p > 1 - dt) {
            const double x = 1 + (p - 1) / dt;
            return x * x;
        }
        return 0;
    }

    // Integral of BLEP across the wrap, for slope discontinuities.
    static double blamp(double p, double dt) noexcept
    {
        if (dt <= 0) return 0;
        const double distance = p < 0.5 ? p : 1 - p;
        if (distance >= dt) return 0;
        const double x = 1 - distance / dt;
        return dt * x * x * x / 3;
    }

    double sample(double dt) const noexcept
    {
        const double half = phase_ < 0.5 ? phase_ + 0.5 : phase_ - 0.5;
        switch (waveform_) {
        case Waveform::sine:
            return std::sin(2.0 * std::numbers::pi_v<double> * phase_);
        case Waveform::saw:
            return 2 * phase_ - 1 - blep(phase_, dt);
        case Waveform::square:
            return (phase_ < 0.5 ? 1.0 : -1.0) +
                blep(phase_, dt) - blep(half, dt);
        case Waveform::triangle:
            return 4 * std::abs(phase_ - 0.5) - 1 +
                4 * (blamp(half, dt) - blamp(phase_, dt));
        }
        return 0;
    }

    const Waveform waveform_;
    double sample_rate_ = 48000;
    double phase_ = 0;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_OSCILLATOR_HPP
