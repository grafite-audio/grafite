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

#ifndef GRAFITE_BACKEND_ALSA_ALSA_CAPTURE_HPP
#define GRAFITE_BACKEND_ALSA_ALSA_CAPTURE_HPP

#include <atomic>
#include <cstdint>
#include <optional>
#include <thread>
#include <vector>

#include "grafite/backend/alsa/alsa_backend.hpp"
#include "grafite/io/audio_input_sink.hpp"
#include "grafite/io/audio_stream_spec.hpp"

namespace grafite::io::alsa {

struct CaptureDiagnostics {
    std::uint64_t requested_frames = 0;
    std::uint64_t captured_frames = 0;
    std::uint64_t delivered_frames = 0;
    std::uint64_t read_calls = 0;
    std::uint64_t partial_reads = 0;
    std::uint64_t wait_timeouts = 0;
    std::uint64_t xruns = 0;
    std::uint64_t recoveries = 0;
    int error = 0;
    int cleanup_error = 0;
    bool cancelled = false;
    bool continuous = false;
};

/// One-shot Float32 capture with a finite target frame count or nullopt
/// for continuous capture until cancellation or a terminal error.
/// requested_frames is zero only in continuous mode.
/// The sink receives one planar bus, with the requested channel count.
/// The requested sample rate must match the applied PCM rate.
/// Block buffers are allocated before start; no allocations or logging
/// in our worker loop. ALSA/plugin calls are not hard real-time certified.
/// Lifecycle calls belong to one control thread. The sink must outlive
/// the backend and must not be accessed concurrently without synchronization.
/// After start(), only the worker accesses the PCM until it is joined.
/// Read full diagnostics only after wait() or stop() has returned.
class AlsaCapture final {
public:
    AlsaCapture(
        const PcmConfig& requested, AudioInputSink& sink,
        FrameCount max_block_size, std::uint64_t frames
    );
    AlsaCapture(
        const PcmConfig& requested, AudioInputSink& sink,
        FrameCount max_block_size, std::optional<std::uint64_t> frames
    );
    ~AlsaCapture();

    AlsaCapture(const AlsaCapture&) = delete;
    AlsaCapture& operator=(const AlsaCapture&) = delete;

    [[nodiscard]] const PcmConfig& config() const noexcept
    {
        return pcm_.config();
    }

    /// Applied client rate, channels and effective capture block cap.
    [[nodiscard]] AudioStreamSpec stream_spec() const noexcept
    {
        return {static_cast<double>(config().sample_rate),
                config().channels, block_size_};
    }

    /// Start the capture worker once.
    void start();
    /// Join after natural completion; for continuous capture use stop()
    /// rather than waiting indefinitely.
    void wait();
    /// Request cancellation and join; unread audio is discarded.
    void stop();

    /// Delivered progress and completion of the read phase are the only
    /// live diagnostics. Completion is not a join or cleanup guarantee.
    [[nodiscard]] std::uint64_t delivered_frames() const noexcept
    {
        return delivered_frames_.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool transfer_finished() const noexcept
    {
        return transfer_finished_.load(std::memory_order_acquire);
    }

    [[nodiscard]] CaptureDiagnostics diagnostics() const noexcept
    {
        return diagnostics_;
    }

private:
    void run() noexcept;

    AlsaPcm pcm_;
    AudioInputSink& sink_;
    std::vector<float> interleaved_;
    AudioBuffer planar_;
    FrameCount block_size_ = 0;
    CaptureDiagnostics diagnostics_;
    std::atomic<bool> stop_requested_{false};
    std::atomic<std::uint64_t> delivered_frames_{0};
    std::atomic<bool> transfer_finished_{false};
    std::thread worker_;
    bool started_ = false;
};

}  // namespace grafite::io::alsa

#endif  // GRAFITE_BACKEND_ALSA_ALSA_CAPTURE_HPP
