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

#include "alsa_playback.hpp"

#include <cassert>
#include <stdexcept>
#include <vector>

namespace {

using namespace grafite::io::alsa;

PcmConfig null_config()
{
    PcmConfig config;
    config.device = "null";
    config.period_frames = 128;
    config.buffer_frames = 512;
    return config;
}

void test_complete()
{
    const auto config = null_config();
    constexpr unsigned frames = 1003;
    AlsaPlayback playback(config, std::vector<float>(frames * 2, 0.01F));
    playback.start();
    playback.wait();
    const auto d = playback.diagnostics();
    assert(d.requested_frames == frames);
    assert(d.written_frames == frames);
    assert(d.write_calls > 0);
    assert(d.error == 0 && d.cleanup_error == 0);
    assert(d.xruns == 0 && d.recoveries == 0);
    assert(d.drained && !d.cancelled);
    bool rejected = false;
    try {
        playback.start();
    } catch (const std::logic_error&) {
        rejected = true;
    }
    assert(rejected);
    playback.stop();
}

void test_cancel()
{
    AlsaPlayback playback(null_config(), std::vector<float>(8192, 0.01F));
    playback.start();
    playback.stop();
    playback.stop();
    const auto d = playback.diagnostics();
    assert(d.error == 0 && d.cleanup_error == 0);
    assert(d.written_frames <= d.requested_frames);
    // The null device can finish before the stop request is observed.
    assert(d.cancelled || d.drained);
}

void test_invalid_buffer()
{
    bool rejected = false;
    try {
        AlsaPlayback playback(null_config(), std::vector<float>(3));
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);
}

}  // namespace

int main()
{
    test_complete();
    test_cancel();
    test_invalid_buffer();
    return 0;
}
