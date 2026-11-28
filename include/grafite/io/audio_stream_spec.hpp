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

#ifndef GRAFITE_IO_AUDIO_STREAM_SPEC_HPP
#define GRAFITE_IO_AUDIO_STREAM_SPEC_HPP

#include <cmath>

#include "grafite/core/types.hpp"

namespace grafite::io {

/// Backend-independent description of a single logical audio stream.
/// The rate is exposed to the client, not necessarily the physical rate.
/// max_block_size bounds client processing or transfer blocks, not
/// hardware periods or latency. DSP buffers are planar Sample buffers;
/// native PCM layout, device, timing and buffering are separate concerns.
struct AudioStreamSpec {
    double sample_rate = 0.0;
    ChannelCount channels = 0;
    FrameCount max_block_size = 0;

    /// Structural validity only; does not establish device support.
    [[nodiscard]] bool valid() const noexcept
    {
        return std::isfinite(sample_rate) && sample_rate > 0.0 &&
               channels > 0 && max_block_size > 0;
    }
};

}  // namespace grafite::io

#endif  // GRAFITE_IO_AUDIO_STREAM_SPEC_HPP
