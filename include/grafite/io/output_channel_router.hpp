// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <stdexcept>
#include <utility>

#include "grafite/io/audio_processor.hpp"
#include "grafite/io/channel_routing.hpp"
#include "grafite/io/detail/audio_block_validation.hpp"

namespace grafite::io {

/// Adapt one logical output bus to a fixed channel map. Inputs are
/// passed through unchanged under the inner processor's contract.
/// The inner processor is borrowed and called once per valid block.
/// All storage and routing are prepared before the driver starts.
class OutputChannelRouter final : public AudioProcessor {
public:
    OutputChannelRouter(AudioProcessor& inner, ChannelCount source_channels,
                        FrameCount max_block, ChannelRouting routing)
        : inner_(inner), routing_(std::move(routing)),
          scratch_(source_channels, max_block)
    {
        if (!max_block) throw std::invalid_argument("Empty routing block");
        routing_.validate(source_channels);
    }

    void begin_render_batch(std::optional<HostTime> time) noexcept override
    { inner_.begin_render_batch(time); }

    void end_render_batch() noexcept override
    { inner_.end_render_batch(); }

    /// Quiescent diagnostics only.
    [[nodiscard]] std::uint64_t invalid_blocks() const noexcept
    { return invalid_blocks_; }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        if (!frames) return;
        if (frames > scratch_.frames() || outputs.size() != 1 ||
            outputs[0].channels() != routing_.output_channels() ||
            !outputs[0].valid_for(frames)) {
            ++invalid_blocks_;
            detail::silence_available(outputs, frames);
            return;
        }

        // Do not leak old samples if the inner processor rejects inputs
        // or leaves a valid output prefix unwritten.
        auto logical = scratch_.view();
        logical.clear_prefix(frames);
        std::array<AudioBufferView, 1> inner_outputs{logical};
        inner_.process(inputs, inner_outputs, frames);
        for (FrameCount i = 0; i < frames; ++i)
            routing_.route(logical, outputs[0], i, i);
    }

private:
    AudioProcessor& inner_;
    const ChannelRouting routing_;
    AudioBuffer scratch_;
    std::uint64_t invalid_blocks_ = 0;
};

} // namespace grafite::io
