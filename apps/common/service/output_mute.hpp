// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/io/audio_processor.hpp"
#include "grafite/io/detail/audio_block_validation.hpp"

namespace grafite::app::service {

/// Final service output gate, independent of graph capabilities and ingress.
/// One serialized control owner requests/observes; one processing owner
/// renders. The wrapped processor and gate live until the driver stops.
/// Latest desired state wins; intermediate commands may be superseded.
/// Completion acknowledges the final rendered software block, not the DAC.
class OutputMute final : public io::AudioProcessor {
public:
    using Command = std::uint32_t;
    static_assert(std::atomic<Command>::is_always_lock_free);

    struct State {
        Command request_id, completed_id;
        bool requested_muted, completed_muted;
        bool pending() const noexcept { return request_id != completed_id; }
    };

    OutputMute(io::AudioProcessor& inner, FrameCount max_block,
               FrameCount ramp_frames, std::vector<ChannelCount> inputs,
               std::vector<ChannelCount> outputs)
        : inner_(inner), max_block_(max_block), ramp_frames_(ramp_frames),
          inputs_(std::move(inputs)), outputs_(std::move(outputs))
    {
        if (!max_block_ || !ramp_frames_)
            throw std::invalid_argument("Invalid output mute block or ramp");
    }

    /// Control owner only. Repeating the current target is idempotent.
    /// Exhaustion rejects rather than wrapping the generation counter.
    [[nodiscard]] std::optional<Command> request(bool muted) noexcept
    {
        const auto previous = requested_.load(std::memory_order_relaxed);
        if (bool(previous & 1u) == muted) return previous >> 1;
        if ((previous >> 1) == (std::numeric_limits<Command>::max() >> 1))
            return std::nullopt;
        const auto id = (previous >> 1) + 1u;
        requested_.store((id << 1) | Command(muted),
                         std::memory_order_release);
        return id;
    }

    /// Called only by the serialized control owner (or when quiescent).
    /// completed_muted describes the last completed command, not the
    /// instantaneous gain during a pending transition.
    [[nodiscard]] State state() const noexcept
    {
        const auto requested = requested_.load(std::memory_order_relaxed);
        const auto completed = completed_.load(std::memory_order_acquire);
        return {requested >> 1, completed >> 1, bool(requested & 1u),
                bool(completed & 1u)};
    }

    [[nodiscard]] std::uint64_t invalid_blocks() const noexcept
    { return invalid_blocks_; } // quiescent only

    void begin_render_batch(std::optional<io::HostTime> time) noexcept override
    { inner_.begin_render_batch(time); }
    void end_render_batch() noexcept override { inner_.end_render_batch(); }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        if (!frames) return;
        if (frames > max_block_ || !matches(inputs, inputs_, frames) ||
            !matches(outputs, outputs_, frames)) {
            ++invalid_blocks_;
            io::detail::silence_available(outputs, frames);
            return;
        }
        const auto command = requested_.load(std::memory_order_acquire);
        if (command != active_) {
            active_ = command;
            start_ = gain_;
            target_ = (command & 1u) ? 0.0 : 1.0;
            remaining_ = (start_ == target_) ? 0 : ramp_frames_;
        }

        // Always run the graph and its event ingress, even while muted.
        // Raw metering/protection belong upstream of this final gate.
        inner_.process(inputs, outputs, frames);

        if (!remaining_) {
            if (gain_ == 0.0)
                for (auto out : outputs) out.clear_prefix(frames);
        } else {
            for (FrameCount i = 0; i < frames; ++i) {
                if (remaining_) {
                    --remaining_;
                    gain_ = remaining_ ? target_ + (start_ - target_) *
                        (double(remaining_) / double(ramp_frames_)) : target_;
                }
                for (auto out : outputs)
                    for (ChannelCount ch = 0; ch < out.channels(); ++ch) {
                        auto& sample = out(ch, i);
                        // Explicit zero assignment avoids NaN * 0. During
                        // attenuation also contain nonfinite raw samples
                        // if optional upstream protection was disabled.
                        if (gain_ == 0.0 ||
                            (gain_ < 1.0 && !std::isfinite(sample)))
                            sample = 0;
                        else if (gain_ != 1.0)
                            sample = static_cast<Sample>(sample * gain_);
                    }
            }
        }
        // Only acknowledge after writing all output buses for this block.
        if (!remaining_ && active_ != last_completed_) {
            last_completed_ = active_;
            completed_.store(active_, std::memory_order_release);
        }
    }

private:
    template<class View>
    static bool matches(std::span<View> views,
                        const std::vector<ChannelCount>& widths,
                        FrameCount frames) noexcept
    {
        if (views.size() != widths.size()) return false;
        for (std::size_t i = 0; i < views.size(); ++i)
            if (views[i].channels() != widths[i] || !views[i].valid_for(frames))
                return false;
        return true;
    }

    io::AudioProcessor& inner_;
    const FrameCount max_block_, ramp_frames_;
    const std::vector<ChannelCount> inputs_, outputs_;
    std::atomic<Command> requested_{0}, completed_{0};
    Command active_ = 0, last_completed_ = 0;
    double gain_ = 1.0, start_ = 1.0, target_ = 1.0;
    FrameCount remaining_ = 0;
    std::uint64_t invalid_blocks_ = 0;
};

} // namespace grafite::app::service
