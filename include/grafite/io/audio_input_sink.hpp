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

#ifndef GRAFITE_IO_AUDIO_INPUT_SINK_HPP
#define GRAFITE_IO_AUDIO_INPUT_SINK_HPP

#include "grafite/core/audio_buffer.hpp"

namespace grafite::io {

/// Receives planar input blocks on a backend's serialized capture thread.
/// Implementations must not allocate, block, or throw. The buffer is
/// borrowed only for the duration of the call; frames is the valid prefix.
/// The sink must outlive the backend and be stationary while running.
class AudioInputSink {
public:
    virtual ~AudioInputSink() = default;
    virtual void process_input(
        ConstAudioBufferView input,
        FrameCount frames
    ) noexcept = 0;

protected:
    AudioInputSink() = default;
};

}  // namespace grafite::io

#endif  // GRAFITE_IO_AUDIO_INPUT_SINK_HPP
