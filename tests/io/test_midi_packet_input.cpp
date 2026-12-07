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

#include "../support/check.hpp"

#include <array>
#include <limits>
#include <thread>

#include "grafite/io/midi_packet_input.hpp"

using namespace grafite;
using namespace grafite::io;
using namespace grafite::event;

int main()
{
    GRAFITE_CHECK(map_midi_packet_time(104, 100, 1000, 125, 3).time == 1167);
    GRAFITE_CHECK(map_midi_packet_time(96, 100, 1000, 125, 3).time == 833);
    GRAFITE_CHECK(map_midi_packet_time(0, 100, 1000, 125, 3).fallback);
    GRAFITE_CHECK(map_midi_packet_time(100, 100, 1000, 1, 0).fallback);
    GRAFITE_CHECK(map_midi_packet_time(
        std::numeric_limits<std::uint64_t>::max(), 1, 0, 2, 1).fallback);

    MidiCallbackGate gate;
    using A = MidiCallbackGate::Admission;
    GRAFITE_CHECK(gate.enter() == A::entered);
    std::thread contender([&] { GRAFITE_CHECK(gate.enter() == A::busy); });
    contender.join();
    gate.close();
    GRAFITE_CHECK(gate.active());
    GRAFITE_CHECK(gate.enter() == A::closed);
    gate.leave();
    GRAFITE_CHECK(!gate.active());
    GRAFITE_CHECK(gate.enter() == A::closed);
    MidiCallbackGate reusable;
    GRAFITE_CHECK(reusable.enter() == A::entered);
    reusable.leave();
    GRAFITE_CHECK(reusable.enter() == A::entered);
    reusable.leave();

    ProcessingClock clock(48000);
    ScheduledEventQueue queue(5);
    TimedMidiInput midi(clock, queue, 48);
    MidiPacketInput decoder(midi);
    const std::array<std::uint8_t, 3> note{0x90, 60, 100};
    decoder.receive({0, false}, note);
    GRAFITE_CHECK(decoder.stats().clock_unavailable == 1);
    clock.publish(1000000000, 100);
    const std::array<std::uint8_t, 10> multiple{
        0x90, 60, 100, 0xc1, 7, 0x80, 60, 0xf8, 0, 0xf6};
    decoder.receive({1000000000, true}, multiple);
    GRAFITE_CHECK(decoder.stats().accepted == 5);
    GRAFITE_CHECK(decoder.stats().fallback_packets == 1);
    decoder.receive({1000000000, false}, note);
    GRAFITE_CHECK(decoder.stats().full == 1);
    decoder.receive({999000000, false}, note);
    GRAFITE_CHECK(decoder.stats().out_of_order == 0);
    GRAFITE_CHECK(decoder.stats().full == 2);
    GRAFITE_CHECK(decoder.stats().timing_adjustments == 0);
    GRAFITE_CHECK(decoder.stats().native_timestamp_regressions == 1);
    decoder.receive({3000000000, false}, note);
    GRAFITE_CHECK(decoder.stats().timestamp_out_of_range == 1);

    EventBuffer buffer(8);
    queue.drain(148, 1, buffer.view());
    GRAFITE_CHECK(buffer.size() == 5);
    const std::array<std::uint8_t, 5> status{0x90, 0xc1, 0xf8, 0x80, 0xf6};
    for (std::size_t i = 0; i < status.size(); ++i) {
        GRAFITE_CHECK(MidiEvent::byte(buffer[i], 0) == status[i]);
        GRAFITE_CHECK(buffer[i].frame_offset() == 0);
    }
    const std::array<std::uint8_t, 11> malformed{
        0x90, 60, 0xf4, 1, 0xf0, 2, 3, 0xf7, 4, 0x90, 60};
    decoder.receive({1000000000, false}, malformed);
    GRAFITE_CHECK(decoder.stats().malformed == 3);
    GRAFITE_CHECK(decoder.stats().skipped_sysex_bytes == 4);
    GRAFITE_CHECK(decoder.stats().orphan_data_bytes == 2);
    const std::array<std::uint8_t, 4> fragment{1, 2, 0xf7, 0xf8};
    decoder.receive({1000000000, false}, fragment);
    GRAFITE_CHECK(decoder.stats().orphan_data_bytes == 4);
    decoder.receive({1001000000, false}, note);
    queue.drain(149, 48, buffer.view());
    GRAFITE_CHECK(buffer.size() == 2);
    GRAFITE_CHECK(buffer[0].frame_offset() == 0);
    GRAFITE_CHECK(buffer[1].frame_offset() == 47);
    GRAFITE_CHECK(queue.stats().late == 1);
    GRAFITE_CHECK(queue.stats().delivered == 7);

    // A later native timestamp can map backwards when a new audio
    // anchor follows a scheduling pause. Keep the note-off, not a
    // stuck note, without substituting receipt time for native time.
    ProcessingClock jitter_clock(48000);
    ScheduledEventQueue jitter_queue(8);
    TimedMidiInput jitter_midi(jitter_clock, jitter_queue, 48);
    MidiPacketInput jitter_decoder(jitter_midi);
    const std::array<std::uint8_t, 3> off{0x80, 60, 0};
    jitter_clock.publish(0, 100);
    jitter_decoder.receive({10000000, false}, note); // frame 628
    jitter_clock.publish(11000000, 228);
    jitter_decoder.receive({11000000, false}, off); // 276 -> 628
    GRAFITE_CHECK(jitter_decoder.stats().timing_adjustments == 1);
    GRAFITE_CHECK(jitter_decoder.stats().max_adjustment_frames == 352);
    GRAFITE_CHECK(jitter_decoder.stats().native_timestamp_regressions == 0);
    // Genuinely regressive native timestamp, distinct from anchor jitter.
    jitter_decoder.receive({10000000, false}, note); // 228 -> 628
    GRAFITE_CHECK(jitter_decoder.stats().native_timestamp_regressions == 1);
    GRAFITE_CHECK(jitter_decoder.stats().timing_adjustments == 2);
    GRAFITE_CHECK(jitter_decoder.stats().max_adjustment_frames == 400);
    // Future native time remains intact when it maps after the floor.
    jitter_decoder.receive({21000000, false}, off); // 756
    jitter_queue.drain(628, 1, buffer.view());
    GRAFITE_CHECK(buffer.size() == 3);
    GRAFITE_CHECK(MidiEvent::byte(buffer[0], 0) == 0x90);
    GRAFITE_CHECK(MidiEvent::byte(buffer[1], 0) == 0x80);
    GRAFITE_CHECK(MidiEvent::byte(buffer[2], 0) == 0x90);
    jitter_queue.drain(756, 1, buffer.view());
    GRAFITE_CHECK(buffer.size() == 1 && MidiEvent::byte(buffer[0], 0) == 0x80);
    GRAFITE_CHECK(jitter_decoder.stats().accepted == 4);
    GRAFITE_CHECK(jitter_decoder.stats().out_of_order == 0);
    GRAFITE_CHECK(jitter_queue.stats().late == 0);

    // Explicit packet observation is stable even if the publisher moves
    // between messages; same-time events keep the exact same frame.
    ScheduledEventQueue packet_queue(4);
    TimedMidiInput packet_midi(jitter_clock, packet_queue, 48);
    const auto anchor = packet_midi.snapshot();
    FrameIndex adjustment = 99;
    GRAFITE_CHECK(packet_midi.submit_ordered(anchor, 11000000, note,
        adjustment) == MidiSubmitResult::accepted && adjustment == 0);
    jitter_clock.publish(12000000, 400);
    GRAFITE_CHECK(packet_midi.submit_ordered(anchor, 11000000, off,
        adjustment) == MidiSubmitResult::accepted && adjustment == 0);
    packet_queue.drain(276, 1, buffer.view());
    GRAFITE_CHECK(buffer.size() == 2 && buffer[0].frame_offset() == 0 &&
                  buffer[1].frame_offset() == 0);
}
