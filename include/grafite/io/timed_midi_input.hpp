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

#ifndef GRAFITE_IO_TIMED_MIDI_INPUT_HPP
#define GRAFITE_IO_TIMED_MIDI_INPUT_HPP

#include <atomic>
#include <cstdint>
#include <optional>
#include <span>

#include "grafite/event/midi_event.hpp"
#include "grafite/event/scheduled_event_queue.hpp"
#include "grafite/io/processing_clock.hpp"

namespace grafite::io {

enum class MidiSubmitResult {
    accepted,
    invalid_message,
    clock_unavailable,
    timestamp_out_of_range,
    full,
    out_of_order
};

/// Portable producer-side adapter for complete MIDI 1.0 short messages.
/// The caller decodes native packets/streams and supplies a timestamp in
/// the clock's monotonic timebase. Exactly one producer uses the queue.
/// Clock and queue must outlive the adapter. No allocation, locks, logging
/// or retry in submit(). No running status, SysEx or MIDI 2.0 decoding.
/// Lead is intentional scheduling latency, not a measured hardware delay.
/// Strict submit() rejects decreasing mapped frames. For an explicitly
/// ordered receipt-time stream, submit_arrival() preserves arrival order
/// across changing clock anchors and reports any forward adjustment.
/// Packet streams may explicitly choose the same queue-order policy with
/// one coherent clock snapshot shared by all messages in the packet.
class TimedMidiInput {
public:
    TimedMidiInput(
        const ProcessingClock& clock, event::ScheduledEventQueue& queue,
        FrameIndex lead_frames, std::uint64_t max_distance_ns = 1000000000ULL
    ) noexcept
        : clock_(clock), queue_(queue), lead_frames_(lead_frames),
          max_distance_ns_(max_distance_ns)
    {
    }

    /// Setup only. The optional latch must outlive all submissions.
    /// A valid message could not be scheduled. The consumer may clear
    /// the latch with an acquire exchange at a processing boundary.
    void monitor_loss(std::atomic<bool>& latch) noexcept
    {
        static_assert(std::atomic<bool>::is_always_lock_free);
        loss_ = &latch;
    }

    /// Strict absolute frame; caller owns epoch and horizon policy.
    [[nodiscard]] MidiSubmitResult submit_frame(
        FrameIndex frame, std::span<const std::uint8_t> message) noexcept
    {
        const auto event = decode(message);
        if (!event) return MidiSubmitResult::invalid_message;
        return report(translate(queue_.submit(frame, *event)));
    }

    [[nodiscard]]
    MidiSubmitResult submit(
        HostTime time, std::span<const std::uint8_t> message
    ) noexcept
    {
        return submit_impl(time, message, nullptr);
    }

    /// For monotonically received events from a single serialized producer
    /// (not native timestamps). Correct mapped-frame regressions, never
    /// reorder events, and report the applied correction in frames.
    [[nodiscard]]
    MidiSubmitResult submit_arrival(
        HostTime time, std::span<const std::uint8_t> message,
        FrameIndex& adjustment
    ) noexcept
    {
        adjustment = 0;
        return submit_impl(time, message, &adjustment);
    }

    /// Producer-side observation, sampled once for a native packet.
    [[nodiscard]] std::optional<ProcessingClockAnchor> snapshot() const noexcept
    {
        return clock_.snapshot();
    }

    /// Preserve serialized packet/message order, using the supplied native
    /// timestamp (not receipt time) and a single observation for the packet.
    /// A valid mapped frame below the queue watermark is moved forward;
    /// invalid timestamps, invalid messages and full queues still fail.
    [[nodiscard]] MidiSubmitResult submit_ordered(
        const std::optional<ProcessingClockAnchor>& anchor, HostTime time,
        std::span<const std::uint8_t> message, FrameIndex& adjustment
    ) noexcept
    {
        adjustment = 0;
        return submit_impl(time, message, &adjustment, &anchor);
    }

private:
    std::atomic<bool>* loss_ = nullptr;

    MidiSubmitResult report(MidiSubmitResult result) noexcept
    {
        if (loss_ && result != MidiSubmitResult::accepted)
            loss_->store(true, std::memory_order_release);
        return result;
    }

    MidiSubmitResult submit_impl(
        HostTime time, std::span<const std::uint8_t> message,
        FrameIndex* adjustment,
        const std::optional<ProcessingClockAnchor>* packet_anchor = nullptr
    ) noexcept
    {
        const auto event = decode(message);
        if (!event) return MidiSubmitResult::invalid_message;

        const auto anchor = packet_anchor ? *packet_anchor : clock_.snapshot();
        if (!anchor) {
            return report(MidiSubmitResult::clock_unavailable);
        }
        const auto frame = clock_.map(*anchor, time, lead_frames_,
                                      max_distance_ns_);
        if (!frame) {
            return report(MidiSubmitResult::timestamp_out_of_range);
        }

        const auto result = adjustment
            ? queue_.submit_at_or_after_previous(*frame, *event, *adjustment)
            : queue_.submit(*frame, *event);
        return report(translate(result));
    }

    static std::optional<event::Event> decode(
        std::span<const std::uint8_t> message) noexcept
    {
        if (message.empty() || message.size() != message_size(message[0])) {
            return std::nullopt;
        }
        for (std::size_t i = 1; i < message.size(); ++i) {
            if (message[i] >= 0x80) {
                return std::nullopt;
            }
        }

        switch (message.size()) {
        case 1: return event::MidiEvent::make(0, message[0]);
        case 2: return event::MidiEvent::make(0, message[0], message[1]);
        case 3: return event::MidiEvent::make(0, message[0], message[1],
                                             message[2]);
        default: return std::nullopt;
        }
    }

    static MidiSubmitResult translate(event::SubmitResult result) noexcept
    {
        switch (result) {
        case event::SubmitResult::accepted: return MidiSubmitResult::accepted;
        case event::SubmitResult::full: return MidiSubmitResult::full;
        case event::SubmitResult::out_of_order:
            return MidiSubmitResult::out_of_order;
        case event::SubmitResult::invalid_event:
            return MidiSubmitResult::invalid_message;
        }
        return MidiSubmitResult::invalid_message;
    }

    static std::size_t message_size(std::uint8_t status) noexcept
    {
        if (status >= 0x80 && status < 0xf0) {
            const auto type = status & 0xf0;
            return type == 0xc0 || type == 0xd0 ? 2 : 3;
        }
        switch (status) {
        case 0xf1: case 0xf3: return 2;
        case 0xf2: return 3;
        case 0xf6: case 0xf8: case 0xfa: case 0xfb:
        case 0xfc: case 0xfe: case 0xff: return 1;
        default: return 0;
        }
    }

    const ProcessingClock& clock_;
    event::ScheduledEventQueue& queue_;
    FrameIndex lead_frames_;
    std::uint64_t max_distance_ns_;
};

}  // namespace grafite::io

#endif  // GRAFITE_IO_TIMED_MIDI_INPUT_HPP
