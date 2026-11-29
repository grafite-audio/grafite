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

#ifndef GRAFITE_IO_DETAIL_INPUT_BLOCK_DISPATCH_HPP
#define GRAFITE_IO_DETAIL_INPUT_BLOCK_DISPATCH_HPP

#include <algorithm>

#include "grafite/io/audio_input_sink.hpp"

namespace grafite::io::detail {

/// Deliver a valid planar capture buffer in bounded, borrowed subviews.
/// No copies or allocations; preserve channel stride and sample order.
/// The caller supplies a positive block cap and valid input storage.
inline void deliver_input_blocks(
    AudioInputSink& sink, ConstAudioBufferView input,
    FrameCount max_block_size
) noexcept
{
    if (max_block_size == 0 || input.empty()) {
        return;
    }
    FrameCount offset = 0;
    while (offset < input.frames()) {
        const auto count = std::min(max_block_size, input.frames() - offset);
        sink.process_input(
            ConstAudioBufferView(input.channel(0) + offset,
                                 input.channels(), count,
                                 input.channel_stride()),
            count
        );
        offset += count;
    }
}

}  // namespace grafite::io::detail

#endif  // GRAFITE_IO_DETAIL_INPUT_BLOCK_DISPATCH_HPP
