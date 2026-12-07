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
// ===========================================================================

#include "../support/check.hpp"

#include "alsa_backend.hpp"

#include <stdexcept>

namespace {

using namespace grafite::io::alsa;

void test_null_pcm(Direction direction, Format format)
{
    PcmConfig config;
    config.device = "null";
    config.direction = direction;
    config.format = format;
    config.channels = direction == Direction::playback ? 2 : 1;
    AlsaPcm pcm(config);
    const auto& actual = pcm.config();
    GRAFITE_CHECK(actual.device == config.device);
    GRAFITE_CHECK(actual.direction == direction);
    GRAFITE_CHECK(actual.format == format);
    GRAFITE_CHECK(actual.channels == config.channels);
    GRAFITE_CHECK(actual.sample_rate == config.sample_rate);
    GRAFITE_CHECK(actual.period_frames > 0);
    GRAFITE_CHECK(actual.buffer_frames > actual.period_frames);
}

void test_invalid_config()
{
    PcmConfig config;
    config.device = "null";
    config.buffer_frames = config.period_frames;
    bool rejected = false;
    try {
        AlsaPcm pcm(config);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
}

}  // namespace

int main()
{
    for (const auto direction : {Direction::playback, Direction::capture}) {
        for (const auto format : {Format::float32, Format::signed16}) {
            test_null_pcm(direction, format);
        }
    }
    test_invalid_config();
    return 0;
}
