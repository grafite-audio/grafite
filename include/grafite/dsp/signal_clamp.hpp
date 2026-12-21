// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_SIGNAL_CLAMP_HPP
#define GRAFITE_DSP_SIGNAL_CLAMP_HPP

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "grafite/core/node.hpp"

namespace grafite::dsp {

/// Explicit symmetric sample clamp. Finite in-range samples pass unchanged;
/// nonfinite samples become zero. No gain, smoothing or dynamic limiting.
class SignalClampNode final : public Node {
public:
    explicit SignalClampNode(ChannelCount channels = 1)
    {
        if (!channels) throw std::invalid_argument("Invalid signal clamp width");
        (void)add_audio_input(channels);
        (void)add_audio_output(channels);
    }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        for (ChannelCount ch = 0; ch < output.channels(); ++ch)
            for (FrameCount i = 0; i < context.frames(); ++i) {
                const Sample x = input(ch, i);
                output(ch, i) = std::isfinite(x) ?
                    std::clamp(x, Sample{-1}, Sample{1}) : Sample{0};
            }
    }
};

} // namespace grafite::dsp

#endif // GRAFITE_DSP_SIGNAL_CLAMP_HPP
