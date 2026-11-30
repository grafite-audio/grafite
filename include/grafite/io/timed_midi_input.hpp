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

#include <cstdint>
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
/// Mapping changes can yield an out-of-order rejection; never silently
/// reorder or retimestamp an accepted event.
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

    [[nodiscard]]
    MidiSubmitResult submit(
        HostTime time, std::span<const std::uint8_t> message
    ) noexcept
    {
        if (message.empty() || message.size() != message_size(message[0])) {
            return MidiSubmitResult::invalid_message;
        }
        for (std::size_t i = 1; i < message.size(); ++i) {
            if (message[i] >= 0x80) {
                return MidiSubmitResult::invalid_message;
            }
        }

        const auto anchor = clock_.snapshot();
        if (!anchor) {
            return MidiSubmitResult::clock_unavailable;
        }
        const auto frame = clock_.map(*anchor, time, lead_frames_,
                                      max_distance_ns_);
        if (!frame) {
            return MidiSubmitResult::timestamp_out_of_range;
        }

        event::Event event;
        switch (message.size()) {
        case 1:
            event = event::MidiEvent::make(0, message[0]);
            break;
        case 2:
            event = event::MidiEvent::make(0, message[0], message[1]);
            break;
        case 3:
            event = event::MidiEvent::make(0, message[0], message[1],
                                           message[2]);
            break;
        default:
            return MidiSubmitResult::invalid_message;
        }

        switch (queue_.submit(*frame, event)) {
        case event::SubmitResult::accepted: return MidiSubmitResult::accepted;
        case event::SubmitResult::full: return MidiSubmitResult::full;
        case event::SubmitResult::out_of_order:
            return MidiSubmitResult::out_of_order;
        case event::SubmitResult::invalid_event:
            return MidiSubmitResult::invalid_message;
        }
        return MidiSubmitResult::invalid_message;
    }

private:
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
