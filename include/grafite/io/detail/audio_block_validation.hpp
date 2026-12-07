// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <span>

#include "grafite/core/audio_buffer.hpp"

namespace grafite::io::detail {

// Validate metadata only: callers still own the memory and guarantee
// the declared regions exist and writable output buses do not overlap.
template<class Actual, class Expected>
bool matching_buses(std::span<const Actual> actual,
                    std::span<const Expected> expected,
                    FrameCount frames) noexcept
{
    if (actual.size() != expected.size()) return false;
    for (std::size_t i = 0; i < actual.size(); ++i) {
        if (actual[i].channels() != expected[i].channels() ||
            !actual[i].valid_for(frames) || !expected[i].valid_for(frames))
            return false;
    }
    return true;
}

inline void silence_available(std::span<AudioBufferView> outputs,
                              FrameCount frames) noexcept
{
    for (auto out : outputs) {
        const auto count = std::min(frames, out.frames());
        if (count && out.valid_for(count)) out.clear_prefix(count);
    }
}

} // namespace grafite::io::detail
