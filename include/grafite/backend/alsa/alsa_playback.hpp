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

#ifndef GRAFITE_BACKEND_ALSA_ALSA_PLAYBACK_HPP
#define GRAFITE_BACKEND_ALSA_ALSA_PLAYBACK_HPP

#include <atomic>
#include <cstdint>
#include <optional>
#include <thread>
#include <vector>

#include "grafite/backend/alsa/alsa_backend.hpp"
#include "grafite/io/audio_processor.hpp"
#include "grafite/io/audio_stream_spec.hpp"

namespace grafite::io::alsa {

struct PlaybackDiagnostics {
    std::uint64_t requested_frames = 0;
    std::uint64_t written_frames = 0;
    std::uint64_t processed_frames = 0;
    std::uint64_t write_calls = 0;
    std::uint64_t partial_writes = 0;
    std::uint64_t wait_timeouts = 0;
    std::uint64_t xruns = 0;
    std::uint64_t recoveries = 0;
    int error = 0;
    int cleanup_error = 0;
    bool drained = false;
    bool cancelled = false;
    bool continuous = false;
};

/// One-shot Float32 playback from an owned interleaved sample buffer or
/// a borrowed AudioProcessor with no inputs and one planar output bus.
/// A nullopt frame limit explicitly requests continuous processor playback;
/// requested_frames is zero in that mode, and stop() cancels/joins it.
/// The source must match the requested PCM rate and channel count.
/// Construction and lifecycle calls belong to a single control thread.
/// After start(), only the worker accesses the PCM until it is joined.
/// Read diagnostics only after wait() or stop() has returned.
/// No allocations by our transfer loop or logging on the worker.
/// The processor must obey its real-time contract and outlive playback.
/// Its configured maximum block size must be at least max_block_size.
/// ALSA/plugin calls themselves are not guaranteed hard real-time safe.
class AlsaPlayback final {
public:
    AlsaPlayback(const PcmConfig& requested, std::vector<float> samples);
    AlsaPlayback(
        const PcmConfig& requested, AudioProcessor& processor,
        FrameCount max_block_size, std::optional<std::uint64_t> frames
    );
    ~AlsaPlayback();

    AlsaPlayback(const AlsaPlayback&) = delete;
    AlsaPlayback& operator=(const AlsaPlayback&) = delete;

    [[nodiscard]] const PcmConfig& config() const noexcept
    {
        return pcm_.config();
    }

    /// Applied rate and channels; effective processor block cap, or the
    /// period-sized transfer cap in precomputed-buffer mode.
    [[nodiscard]] AudioStreamSpec stream_spec() const noexcept
    {
        return {static_cast<double>(config().sample_rate),
                config().channels,
                processor_ != nullptr ? block_size_ :
                    static_cast<FrameCount>(config().period_frames)};
    }

    /// Start once. The control thread may then wait or request cancellation.
    void start();
    /// Join after natural completion, draining queued audio for finite runs.
    /// A continuous run must be stopped rather than waited on indefinitely.
    void wait();
    /// Request cancellation, discard queued audio and join.
    void stop();

    /// Thread-safe completion of the write phase (including error/cancel).
    /// False before start; true before drain/cleanup, not a join substitute.
    [[nodiscard]] bool transfer_finished() const noexcept
    {
        return transfer_finished_.load(std::memory_order_acquire);
    }

    [[nodiscard]] PlaybackDiagnostics diagnostics() const noexcept
    {
        return diagnostics_;
    }

private:
    void prepare();
    void run() noexcept;

    AlsaPcm pcm_;
    std::vector<float> samples_;
    AudioProcessor* processor_ = nullptr;
    AudioBuffer planar_;
    FrameCount block_size_ = 0;
    PlaybackDiagnostics diagnostics_;
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> transfer_finished_{false};
    std::thread worker_;
    bool started_ = false;
};

}  // namespace grafite::io::alsa

#endif  // GRAFITE_BACKEND_ALSA_ALSA_PLAYBACK_HPP
