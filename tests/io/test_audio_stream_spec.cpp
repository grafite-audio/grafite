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

#include "../support/check.hpp"

#include <limits>

#include "grafite/io/audio_stream_spec.hpp"

int main()
{
    using grafite::io::AudioStreamSpec;
    const AudioStreamSpec valid{48000.0, 2, 512};
    const AudioStreamSpec empty{};
    const AudioStreamSpec zero_rate{0.0, 2, 512};
    const AudioStreamSpec negative_rate{-48000.0, 2, 512};
    const AudioStreamSpec nan_rate{
        std::numeric_limits<double>::quiet_NaN(), 2, 512
    };
    const AudioStreamSpec infinite_rate{
        std::numeric_limits<double>::infinity(), 2, 512
    };
    const AudioStreamSpec zero_channels{48000.0, 0, 512};
    const AudioStreamSpec zero_block{48000.0, 2, 0};
    GRAFITE_CHECK(valid.valid());
    GRAFITE_CHECK(!empty.valid());
    GRAFITE_CHECK(!zero_rate.valid());
    GRAFITE_CHECK(!negative_rate.valid());
    GRAFITE_CHECK(!nan_rate.valid());
    GRAFITE_CHECK(!infinite_rate.valid());
    GRAFITE_CHECK(!zero_channels.valid());
    GRAFITE_CHECK(!zero_block.valid());
    return 0;
}
