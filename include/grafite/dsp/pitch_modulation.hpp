// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_PITCH_MODULATION_HPP
#define GRAFITE_DSP_PITCH_MODULATION_HPP

#include <algorithm>
#include <cmath>
#include <limits>

#include "grafite/core/node.hpp"

namespace grafite::dsp {

/// Sampled frequency (Hz) multiplied by an exponential pitch ratio.
/// Semitone CV is bounded to +/-24, invalid CV is neutral.
/// No phase, smoothing, allocation or Nyquist policy.
class PitchModulationNode final : public Node {
public:
    static constexpr double maximum_semitones = 24;

    PitchModulationNode()
    {
        (void)add_audio_input(1);
        (void)add_audio_input(1);
        (void)add_audio_output(1);
    }

    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto frequency = context.audio_input(AudioInputIndex{0});
        const auto modulation = context.audio_input(AudioInputIndex{1});
        auto output = context.audio_output(AudioOutputIndex{0});
        for (FrameCount i = 0; i < context.frames(); ++i) {
            const double hz = frequency(0, i), cv = modulation(0, i);
            if (!std::isfinite(hz) || hz < 0) {
                output(0, i) = 0;
                continue;
            }
            if (!std::isfinite(cv) || cv == 0 || hz == 0) {
                output(0, i) = frequency(0, i);
                continue;
            }
            const double result = hz * std::exp2(
                std::clamp(cv, -maximum_semitones, maximum_semitones) / 12);
            output(0, i) = std::isfinite(result) &&
                result <= std::numeric_limits<Sample>::max() ?
                static_cast<Sample>(result) : 0;
        }
    }
};

} // namespace grafite::dsp

#endif // GRAFITE_DSP_PITCH_MODULATION_HPP
