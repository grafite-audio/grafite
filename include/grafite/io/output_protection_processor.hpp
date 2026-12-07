// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "grafite/io/audio_processor.hpp"
#include "grafite/io/detail/audio_block_validation.hpp"

namespace grafite::io {

/// Optional final-output protection, not a DSP limiter. A nonfinite
/// sample becomes zero; finite samples outside [-1,1] are hard clipped.
/// Disabled mode is transparent. Statistics are read only when stopped.
/// The wrapped processor and supplied storage must outlive processing.
class OutputProtectionProcessor final : public AudioProcessor {
public:
    explicit OutputProtectionProcessor(AudioProcessor& inner,
                                       bool enabled = true) noexcept
        : inner_(inner), enabled_(enabled) {}

    struct Stats {
        std::uint64_t clipped = 0;
        std::uint64_t nonfinite = 0;
        std::uint64_t invalid_blocks = 0;
    };

    [[nodiscard]] Stats stats() const noexcept { return stats_; }

    void begin_render_batch(std::optional<HostTime> time) noexcept override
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
        if (!frames) return;
        for (auto out : outputs) {
            if (!out.valid_for(frames)) {
                ++stats_.invalid_blocks;
                detail::silence_available(outputs, frames);
                return;
            }
        }
        inner_.process(inputs, outputs, frames);
        if (!enabled_) return;
        for (auto out : outputs) {
            for (ChannelCount ch = 0; ch < out.channels(); ++ch) {
                for (FrameCount i = 0; i < frames; ++i) {
                    auto& x = out(ch, i);
                    if (!std::isfinite(x)) {
                        x = 0;
                        ++stats_.nonfinite;
                    } else if (x < -1 || x > 1) {
                        x = std::clamp(x, -1.0F, 1.0F);
                        ++stats_.clipped;
                    }
                }
            }
        }
    }

private:
    AudioProcessor& inner_;
    const bool enabled_;
    Stats stats_;
};

} // namespace grafite::io
