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

#ifndef GRAFITE_IO_MIDI_PACKET_INPUT_HPP
#define GRAFITE_IO_MIDI_PACKET_INPUT_HPP

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

#include "grafite/io/timed_midi_input.hpp"

namespace grafite::io {

/// Convert ticks relative to a simultaneous monotonic observation. Zero
/// denotes an unspecified native time; invalid conversion is explicit.
struct MidiPacketTime {
    HostTime time;
    bool fallback;
};

[[nodiscard]] inline MidiPacketTime map_midi_packet_time(
    std::uint64_t ticks, std::uint64_t reference_ticks,
    HostTime reference_ns, std::uint32_t numerator,
    std::uint32_t denominator) noexcept
{
    if (!ticks || !numerator || !denominator) {
        return {reference_ns, true};
    }
    const bool earlier = ticks < reference_ticks;
    const auto delta = earlier ? reference_ticks - ticks :
        ticks - reference_ticks;
    const long double ns = std::round(
        static_cast<long double>(delta) * numerator / denominator);
    const long double result = static_cast<long double>(reference_ns) +
        (earlier ? -ns : ns);
    const auto limit = std::ldexp(1.0L, 63);
    if (!std::isfinite(result) || result < -limit || result >= limit) {
        return {reference_ns, true};
    }
    return {static_cast<HostTime>(result), false};
}

/// A one-shot nonblocking admission gate. Concurrent callbacks are
/// rejected, not queued or spun. Close permanently prevents new access;
/// control-side shutdown waits until active() is false.
class MidiCallbackGate {
public:
    enum class Admission { entered, busy, closed };

    [[nodiscard]] Admission enter() noexcept
    {
        unsigned expected = 0;
        if (state_.compare_exchange_strong(expected, 1)) {
            return Admission::entered;
        }
        return (expected & 2U) ? Admission::closed : Admission::busy;
    }

    void leave() noexcept { state_.fetch_and(~1U); }
    void close() noexcept { state_.fetch_or(2U); }
    [[nodiscard]] bool active() const noexcept
    {
        return (state_.load() & 1U) != 0;
    }

private:
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::atomic<unsigned> state_{0};
};

struct MidiPacketStats {
    std::uint64_t packets = 0;
    std::uint64_t bytes = 0;
    std::uint64_t fallback_packets = 0;
    std::uint64_t messages = 0;
    std::uint64_t accepted = 0;
    std::uint64_t invalid_message = 0;
    std::uint64_t clock_unavailable = 0;
    std::uint64_t timestamp_out_of_range = 0;
    std::uint64_t full = 0;
    std::uint64_t out_of_order = 0;
    std::uint64_t malformed = 0;
    std::uint64_t skipped_sysex_bytes = 0;
    std::uint64_t orphan_data_bytes = 0;
    std::uint64_t timing_adjustments = 0;
    FrameIndex max_adjustment_frames = 0;
    std::uint64_t native_timestamp_regressions = 0;
};

/// Decode packets of complete MIDI 1.0 messages without running status.
/// No allocation, no cross-packet short-message assembly. SysEx packets
/// and data-only continuation bytes are discarded, not reconstructed.
/// One serialized producer; stats may be read only while quiescent.
/// All complete messages in a packet share its original time and one
/// clock observation. Preserve packet traversal order at the queue floor,
/// including genuine native time regressions (reported separately).
/// Recreate the decoder with a new stream; no cross-stream watermark.
class MidiPacketInput {
public:
    explicit MidiPacketInput(TimedMidiInput& input) noexcept : input_(input) {}

    void receive(MidiPacketTime time,
                 std::span<const std::uint8_t> bytes) noexcept
    {
        ++stats_.packets;
        stats_.bytes += bytes.size();
        if (time.fallback) {
            ++stats_.fallback_packets;
        } else {
            if (previous_native_time_ && time.time < *previous_native_time_) {
                ++stats_.native_timestamp_regressions;
            }
            previous_native_time_ = time.time;
        }
        const auto anchor = input_.snapshot();
        std::array<std::uint8_t, 3> message{};
        std::size_t used = 0, needed = 0;
        bool sysex = false;
        for (auto byte : bytes) {
            if (byte >= 0xf8) {
                if (byte == 0xf9 || byte == 0xfd) {
                    ++stats_.malformed;
                } else {
                    submit(anchor, time.time, {&byte, 1});
                }
                continue;
            }
            if (sysex && (byte < 0x80 || byte == 0xf7)) {
                ++stats_.skipped_sysex_bytes;
                if (byte == 0xf7) {
                    sysex = false;
                }
                continue;
            }
            if (byte >= 0x80) {
                sysex = false;
                if (used) {
                    ++stats_.malformed;
                }
                used = needed = 0;
                if (byte == 0xf0 || byte == 0xf7) {
                    ++stats_.skipped_sysex_bytes;
                    sysex = byte == 0xf0;
                    continue;
                }
                needed = size(byte);
                if (!needed) {
                    ++stats_.malformed;
                    continue;
                }
                message[used++] = byte;
            } else if (used) {
                message[used++] = byte;
            } else {
                ++stats_.orphan_data_bytes;
            }
            if (used && used == needed) {
                submit(anchor, time.time, {message.data(), used});
                used = needed = 0;
            }
        }
        if (used) {
            ++stats_.malformed;
        }
    }

    [[nodiscard]] MidiPacketStats stats() const noexcept { return stats_; }

private:
    static std::size_t size(std::uint8_t status) noexcept
    {
        if (status < 0xf0) {
            const auto type = status & 0xf0;
            return type == 0xc0 || type == 0xd0 ? 2 : 3;
        }
        switch (status) {
        case 0xf1: case 0xf3: return 2;
        case 0xf2: return 3;
        case 0xf6: return 1;
        default: return 0;
        }
    }

    void submit(const std::optional<ProcessingClockAnchor>& anchor,
                HostTime time, std::span<const std::uint8_t> message) noexcept
    {
        ++stats_.messages;
        FrameIndex adjustment = 0;
        switch (input_.submit_ordered(anchor, time, message, adjustment)) {
        case MidiSubmitResult::accepted:
            ++stats_.accepted;
            if (adjustment) {
                ++stats_.timing_adjustments;
                stats_.max_adjustment_frames = std::max(
                    stats_.max_adjustment_frames, adjustment);
            }
            break;
        case MidiSubmitResult::invalid_message: ++stats_.invalid_message; break;
        case MidiSubmitResult::clock_unavailable: ++stats_.clock_unavailable; break;
        case MidiSubmitResult::timestamp_out_of_range:
            ++stats_.timestamp_out_of_range; break;
        case MidiSubmitResult::full: ++stats_.full; break;
        case MidiSubmitResult::out_of_order: ++stats_.out_of_order; break;
        }
    }

    TimedMidiInput& input_;
    MidiPacketStats stats_{};
    std::optional<HostTime> previous_native_time_;
};

}  // namespace grafite::io

#endif  // GRAFITE_IO_MIDI_PACKET_INPUT_HPP
