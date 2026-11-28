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

#ifndef GRAFITE_ALSA_PLAYBACK_HPP
#define GRAFITE_ALSA_PLAYBACK_HPP

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#include "alsa_backend.hpp"

namespace grafite::io::alsa {

struct PlaybackDiagnostics {
    std::uint64_t requested_frames = 0;
    std::uint64_t written_frames = 0;
    std::uint64_t write_calls = 0;
    std::uint64_t partial_writes = 0;
    std::uint64_t wait_timeouts = 0;
    std::uint64_t xruns = 0;
    std::uint64_t recoveries = 0;
    int error = 0;
    int cleanup_error = 0;
    bool drained = false;
    bool cancelled = false;
};

/// One-shot playback of an owned, finite, interleaved Float32 buffer.
/// The sample buffer must match the applied PCM rate and channel count.
/// Construction and lifecycle calls belong to a single control thread.
/// After start(), only the worker accesses the PCM until it is joined.
/// Read diagnostics only after wait() or stop() has returned.
/// No DSP, allocations by our transfer loop, or logging on the worker.
/// ALSA/plugin calls themselves are not guaranteed hard real-time safe.
class AlsaPlayback final {
public:
    AlsaPlayback(const PcmConfig& requested, std::vector<float> samples);
    ~AlsaPlayback();

    AlsaPlayback(const AlsaPlayback&) = delete;
    AlsaPlayback& operator=(const AlsaPlayback&) = delete;

    [[nodiscard]] const PcmConfig& config() const noexcept
    {
        return pcm_.config();
    }

    /// Start once. The control thread may then wait or request cancellation.
    void start();
    /// Join after natural completion, draining queued audio.
    void wait();
    /// Request cancellation, discard queued audio and join.
    void stop();

    [[nodiscard]] PlaybackDiagnostics diagnostics() const noexcept
    {
        return diagnostics_;
    }

private:
    void run() noexcept;

    AlsaPcm pcm_;
    std::vector<float> samples_;
    PlaybackDiagnostics diagnostics_;
    std::atomic<bool> stop_requested_{false};
    std::thread worker_;
    bool started_ = false;
};

}  // namespace grafite::io::alsa

#endif  // GRAFITE_ALSA_PLAYBACK_HPP
