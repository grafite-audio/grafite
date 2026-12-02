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

/// Phase-continuous sine oscillator. Mono frequency input in Hz; identical
/// output in each requested channel. Phase starts at zero and advances
/// after rendering each sample. Nonfinite, negative and above-Nyquist
/// frequencies produce silence and freeze phase; zero freezes phase.
/// No implicit tuning, modulation smoothing or phase reset on note changes.
class OscillatorNode final : public Node {
public:
    explicit OscillatorNode(ChannelCount channels = 1)
    {
        if (!channels) {
            throw std::invalid_argument("Oscillator needs an output channel");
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

    void process(const ProcessContext& context) noexcept override
    {
        const auto frequency = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        for (FrameCount i = 0; i < context.frames(); ++i) {
            const double hz = frequency(0, i);
            Sample value = 0;
            if (std::isfinite(hz) && hz >= 0 && hz <= sample_rate_ * 0.5) {
                value = static_cast<Sample>(
                    std::sin(2.0 * std::numbers::pi_v<double> * phase_));
                phase_ += hz / sample_rate_;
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
    double sample_rate_ = 48000;
    double phase_ = 0;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_OSCILLATOR_HPP
