// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <cstdint>
#include <stdexcept>
#include <vector>

#include "grafite/io/audio_processor.hpp"
#include "grafite/io/detail/audio_block_validation.hpp"

namespace grafite::io {

/// Adapt a playback-only driver to an inner processor with logical inputs.
/// All input buses are immutable zero-filled storage. Output validation
/// remains the inner processor's responsibility. The inner processor must
/// outlive this adapter; no capture device is opened or implied.
class SilentInputProcessor final : public AudioProcessor {
public:
    SilentInputProcessor(AudioProcessor& inner,
                         std::span<const ChannelCount> input_widths,
                         FrameCount max_block)
        : inner_(inner), max_block_(max_block)
    {
        if (!max_block) throw std::invalid_argument("Empty silent input block");
        buffers_.reserve(input_widths.size());
        views_.reserve(input_widths.size());
        for (const auto width : input_widths) {
            if (!width) throw std::invalid_argument("Empty silent input bus");
            buffers_.emplace_back(width, max_block);
            buffers_.back().clear();
            views_.push_back(buffers_.back().view());
        }
    }

    SilentInputProcessor(const SilentInputProcessor&) = delete;
    SilentInputProcessor& operator=(const SilentInputProcessor&) = delete;

    void begin_render_batch(std::optional<HostTime> time) noexcept override
    { inner_.begin_render_batch(time); }
    void end_render_batch() noexcept override { inner_.end_render_batch(); }

    [[nodiscard]] std::uint64_t invalid_blocks() const noexcept
    { return invalid_blocks_; }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        if (!frames) return;
        if (!inputs.empty() || frames > max_block_) {
            ++invalid_blocks_;
            detail::silence_available(outputs, frames);
            return;
        }
        inner_.process(views_, outputs, frames);
    }

private:
    AudioProcessor& inner_;
    const FrameCount max_block_;
    std::vector<AudioBuffer> buffers_;
    std::vector<ConstAudioBufferView> views_;
    std::uint64_t invalid_blocks_ = 0;
};

} // namespace grafite::io
