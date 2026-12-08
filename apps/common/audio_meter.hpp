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

#ifndef GRAFITE_APP_AUDIO_METER_HPP
#define GRAFITE_APP_AUDIO_METER_HPP

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "grafite/io/audio_processor.hpp"

namespace grafite::app {

using io::AudioProcessor;

/// Shared application metering on the audio thread; inspect after output stop.
class Meter final : public AudioProcessor {
public:
    explicit Meter(AudioProcessor& inner) : inner_(inner) {}

    void begin_render_batch(std::optional<io::HostTime> time) noexcept override
    {
        inner_.begin_render_batch(time);
    }

    void end_render_batch() noexcept override
    {
        inner_.end_render_batch();
    }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        inner_.process(inputs, outputs, frames);
        for (auto out : outputs) {
            if (!out.valid_for(frames)) continue;
            for (ChannelCount ch = 0; ch < out.channels(); ++ch) {
                for (FrameCount i = 0; i < frames; ++i) {
                    const double x = out(ch, i);
                    if (std::isfinite(x)) {
                        ++finite;
                        sum += x * x;
                        peak = std::max(peak, std::abs(x));
                    } else {
                        ++nonfinite;
                    }
                }
            }
        }
    }

    AudioProcessor& inner_;
    std::uint64_t finite = 0, nonfinite = 0;
    double sum = 0, peak = 0;
};

}  // namespace grafite::app

#endif  // GRAFITE_APP_AUDIO_METER_HPP
