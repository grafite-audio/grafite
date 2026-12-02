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

#include <cmath>
#include <stdexcept>

#include "grafite/dsp/adsr.hpp"

namespace grafite::dsp {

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
        : state_(spec)
    {
        if (!channels) {
            throw std::invalid_argument("Envelope requires an audio channel");
        }
        (void)add_audio_input(channels);
        (void)add_audio_input(1);
        (void)add_audio_input(1);
        (void)add_audio_output(channels);
    }

    void prepare(const ProcessSpec& spec) override { state_.prepare(spec); }
    void reset() noexcept override { state_.reset(); }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(AudioInputIndex{0});
        const auto gate = context.audio_input(AudioInputIndex{1});
        const auto amplitude = context.audio_input(AudioInputIndex{2});
        auto output = context.audio_output(AudioOutputIndex{0});
        for (FrameCount i = 0; i < context.frames(); ++i) {
            const auto level = state_.next(gate(0, i));
            const auto a = amplitude(0, i);
            const auto gain = level *
                (std::isfinite(a) && a >= 0 && a <= 1 ? a : 0);
            for (ChannelCount ch = 0; ch < output.channels(); ++ch) {
                output(ch, i) = input(ch, i) * gain;
            }
        }
    }

private:
    AdsrState state_;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_ENVELOPE_HPP
