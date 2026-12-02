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

#ifndef GRAFITE_DSP_VCA_HPP
#define GRAFITE_DSP_VCA_HPP

#include <cmath>
#include <stdexcept>

#include "grafite/core/node.hpp"

namespace grafite::dsp {

/// Multichannel amplitude multiplier with a mono sampled gain input.
/// Gain in [0,4]; invalid gain silences the sample. No smoothing or clipping.
/// Unconnected gain input is silence, not unity.
class VcaNode final : public Node {
public:
    explicit VcaNode(ChannelCount channels = 1)
    {
        if (!channels) {
            throw std::invalid_argument("VCA requires an audio channel");
        }
        (void)add_audio_input(channels);
        (void)add_audio_input(1);
        (void)add_audio_output(channels);
    }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(AudioInputIndex{0});
        const auto gain = context.audio_input(AudioInputIndex{1});
        auto output = context.audio_output(AudioOutputIndex{0});
        for (FrameCount i = 0; i < context.frames(); ++i) {
            const auto g = gain(0, i);
            const bool valid = std::isfinite(g) && g > 0 && g <= 4;
            for (ChannelCount ch = 0; ch < output.channels(); ++ch) {
                output(ch, i) = valid ? input(ch, i) * g : 0;
            }
        }
    }
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_VCA_HPP
