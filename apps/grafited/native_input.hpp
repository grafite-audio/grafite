// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "grafite/core/process_context.hpp"
#include "grafite/io/ring_buffer_input_sink.hpp"
#include "grafite/io/ring_buffer_engine_processor.hpp"
#include "grafite/io/ring_buffer_playback_processor.hpp"
#include "grafite/session/session_definition.hpp"

namespace grafite::daemon {

/// Current native capture is a single explicit mono logical input.
/// Validate before opening a device; no implicit selection or downmix.
inline void validate_native_input_binding(
    const std::string& bus,
    const std::vector<session::AudioBinding>& bindings,
    const std::vector<ChannelCount>& widths)
{
    if (bindings.size() != 1 || widths.size() != 1 ||
        widths[0] != 1 || bindings[0].identity.id != bus)
        throw std::invalid_argument(
            "Native capture requires the explicitly named sole mono input bus");
}

/// Conservative initial policy, not measured physical latency.
/// Bound storage by the daemon's existing processing limits.
struct NativeInputBufferSpec {
    FrameCount target, capacity;
};

inline NativeInputBufferSpec native_input_buffer_spec(const ProcessSpec& spec)
{
    if (!std::isfinite(spec.sample_rate) || spec.sample_rate < 8000 ||
        spec.sample_rate > 192000 || spec.max_block_size < 16 ||
        spec.max_block_size > 4096)
        throw std::invalid_argument("Invalid native input processing spec");
    const auto target = std::max(4 * spec.max_block_size,
        static_cast<FrameCount>(std::ceil(0.05 * spec.sample_rate)));
    return {target, 4 * target};
}

/// Portable capture-to-playback bridge; one producer and one consumer.
/// Both drivers use the session's logical rate, not a common physical clock.
/// Ownership stays here until both drivers quiesce. The downstream
/// processor expects one mono input and one stereo (physical) output.
class NativeInputBridge final : public io::AudioProcessor {
public:
    NativeInputBridge(io::AudioProcessor& downstream, const ProcessSpec& spec)
        : max_block_(spec.max_block_size), buffers_(native_input_buffer_spec(spec)),
          ring_(1, buffers_.capacity), sink_(ring_),
          source_(ring_, spec.sample_rate, spec.sample_rate, buffers_.target,
              1.0F, io::ChannelRouting({0}),
              io::FifoDriftController(1.0, buffers_.target, 300.0, 0.1, 1.0, 0.25)),
          adapter_(source_, downstream, max_block_, 1)
    {}

    [[nodiscard]] io::AudioInputSink& sink() noexcept { return sink_; }
    [[nodiscard]] NativeInputBufferSpec buffer_spec() const noexcept { return buffers_; }

    void begin_render_batch(std::optional<io::HostTime> time) noexcept override
    { adapter_.begin_render_batch(time); }
    void end_render_batch() noexcept override { adapter_.end_render_batch(); }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        if (!frames) return;
        if (!inputs.empty() || frames > max_block_ || outputs.size() != 1 ||
            outputs[0].channels() != 2 || !outputs[0].valid_for(frames)) {
            ++invalid_blocks_;
            io::detail::silence_available(outputs, frames);
            return;
        }
        adapter_.process({}, outputs, frames);
    }

    struct Diagnostics {
        io::RingBufferInputSink::Diagnostics capture;
        std::uint64_t invalid_blocks, underflow_events, underflow_frames,
            recovery_events;
        FrameCount pending_frames, peak_occupancy;
        double drift_ppm;
        [[nodiscard]] bool healthy() const noexcept
        {
            return !capture.invalid_blocks && !capture.dropped_frames &&
                !invalid_blocks && !underflow_frames &&
                std::isfinite(drift_ppm) && std::abs(drift_ppm) <= 300.0 &&
                capture.written_frames > pending_frames;
        }
    };

    /// Both drivers must have stopped before inspecting the aggregate.
    [[nodiscard]] Diagnostics diagnostics() const noexcept
    {
        return {sink_.diagnostics(),
            invalid_blocks_ + adapter_.invalid_blocks() + source_.invalid_blocks(),
            source_.underflow_events(), source_.underflow_frames(),
            source_.recovery_events(), ring_.available_read(),
            source_.peak_occupancy(), source_.drift_correction_ppm()};
    }

private:
    const FrameCount max_block_;
    const NativeInputBufferSpec buffers_;
    io::AudioRingBuffer ring_;
    io::RingBufferInputSink sink_;
    io::RingBufferPlaybackProcessor source_;
    io::RingBufferEngineProcessor adapter_;
    std::uint64_t invalid_blocks_ = 0;
};

/// One RuntimeSession driver with two separately owned native streams.
/// Start producer then consumer; stop consumer then producer. If either
/// operation throws, RuntimeSession destroys this driver before releasing
/// its host; member destruction quiesces playback before capture.
template<class Capture, class Playback>
class CapturePlaybackDriver {
public:
    CapturePlaybackDriver(std::unique_ptr<Capture> capture,
                          std::unique_ptr<Playback> playback)
        : capture_(std::move(capture)), playback_(std::move(playback))
    {
        if (!capture_ || !playback_)
            throw std::invalid_argument("Missing native stream");
    }

    void start() { capture_->start(); playback_->start(); }
    void stop() { playback_->stop(); capture_->stop(); }

    [[nodiscard]] const Capture& capture() const noexcept { return *capture_; }
    [[nodiscard]] const Playback& playback() const noexcept { return *playback_; }

private:
    std::unique_ptr<Capture> capture_;
    std::unique_ptr<Playback> playback_;
};

/// Control-side capture progress watchdog; no physical clock assumption.
/// Time is injectable to test stalls without sleeping or opening a device.
class CaptureProgress {
public:
    using Clock = std::chrono::steady_clock;
    [[nodiscard]] bool stalled(std::uint64_t frames, Clock::time_point now) noexcept
    {
        if (last_ && frames < frames_) return true;
        if (!last_ || frames > frames_) {
            last_ = now;
            frames_ = frames;
        }
        return now - *last_ >= std::chrono::seconds(2);
    }
private:
    std::optional<Clock::time_point> last_;
    std::uint64_t frames_ = 0;
};

} // namespace grafite::daemon
