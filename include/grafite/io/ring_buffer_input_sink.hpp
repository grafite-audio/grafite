// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <cstdint>

#include "grafite/io/audio_input_sink.hpp"
#include "grafite/io/audio_ring_buffer.hpp"

namespace grafite::io {

/// One capture producer writes complete frames to a borrowed SPSC FIFO.
/// Invalid blocks are rejected, excess frames discarded (never overwrite
/// unread samples). Counters are producer-owned; inspect after quiescence.
class RingBufferInputSink final : public AudioInputSink {
public:
    explicit RingBufferInputSink(AudioRingBuffer& ring) : ring_(ring) {}
    RingBufferInputSink(const RingBufferInputSink&) = delete;
    RingBufferInputSink& operator=(const RingBufferInputSink&) = delete;

    struct Diagnostics {
        std::uint64_t received_frames = 0, written_frames = 0;
        std::uint64_t dropped_frames = 0, overflow_events = 0;
        std::uint64_t invalid_blocks = 0;
    };

    [[nodiscard]] Diagnostics diagnostics() const noexcept { return stats_; }

    void process_input(ConstAudioBufferView input, FrameCount frames) noexcept override
    {
        if (!frames) return;
        if (input.channels() != ring_.channels() || !input.valid_for(frames)) {
            ++stats_.invalid_blocks;
            return;
        }
        stats_.received_frames += frames;
        const auto written = ring_.write(input, frames);
        stats_.written_frames += written;
        if (written != frames) {
            stats_.dropped_frames += frames - written;
            ++stats_.overflow_events;
        }
    }

private:
    AudioRingBuffer& ring_;
    Diagnostics stats_;
};

} // namespace grafite::io
