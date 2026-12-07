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

#include <initializer_list>
#include "alsa_midi_message.hpp"
#include "grafite/io/timed_midi_input.hpp"

using namespace grafite;
using namespace grafite::backend::alsa::detail;

int main()
{
    snd_seq_event_t e{};
    ShortMessage m;
    auto expect = [&](std::initializer_list<unsigned> bytes) {
        GRAFITE_CHECK(decode(e, m) == DecodeResult::message);
        GRAFITE_CHECK(m.size == bytes.size());
        unsigned i = 0;
        for (auto byte : bytes) GRAFITE_CHECK(m.bytes[i++] == byte);
    };
    e.type = SND_SEQ_EVENT_NOTEON;
    e.data.note.channel = 2;
    e.data.note.note = 60;
    e.data.note.velocity = 100;
    expect({0x92, 60, 100});
    e.data.note.velocity = 0;
    expect({0x92, 60, 0});
    e.type = SND_SEQ_EVENT_NOTEOFF;
    expect({0x82, 60, 0});
    e.type = SND_SEQ_EVENT_KEYPRESS;
    expect({0xa2, 60, 0});
    e.data.note.channel = 16;
    GRAFITE_CHECK(decode(e, m) == DecodeResult::invalid && m.size == 0);
    e = {};
    e.type = SND_SEQ_EVENT_CONTROLLER;
    e.data.control.channel = 15;
    e.data.control.param = 64;
    e.data.control.value = 127;
    expect({0xbf, 64, 127});
    e.data.control.param = 128;
    GRAFITE_CHECK(decode(e, m) == DecodeResult::invalid);
    e.type = SND_SEQ_EVENT_PGMCHANGE;
    expect({0xcf, 127});
    e.type = SND_SEQ_EVENT_CHANPRESS;
    expect({0xdf, 127});
    e.type = SND_SEQ_EVENT_PITCHBEND;
    e.data.control.value = -8192;
    expect({0xef, 0, 0});
    e.data.control.value = 0;
    expect({0xef, 0, 64});
    e.data.control.value = 8191;
    expect({0xef, 127, 127});
    e.data.control.value = 8192;
    GRAFITE_CHECK(decode(e, m) == DecodeResult::invalid);
    e.type = SND_SEQ_EVENT_SONGPOS;
    e.data.control.value = 16383;
    expect({0xf2, 127, 127});
    e.type = SND_SEQ_EVENT_CLOCK;
    expect({0xf8});
    e.type = SND_SEQ_EVENT_SYSEX;
    GRAFITE_CHECK(decode(e, m) == DecodeResult::unsupported && m.size == 0);
    e.type = SND_SEQ_EVENT_CONTROL14;
    GRAFITE_CHECK(decode(e, m) == DecodeResult::unsupported);
    e.type = SND_SEQ_EVENT_NOTEON;
    e.data.note.channel = 0;
    e.data.note.note = 69;
    e.data.note.velocity = 100;
    expect({0x90, 69, 100});
    io::ProcessingClock clock(48000);
    event::ScheduledEventQueue queue(8);
    io::TimedMidiInput midi(clock, queue, 48);
    clock.publish(1000000000, 100);
    GRAFITE_CHECK(midi.submit(1001000000, m.view()) ==
           io::MidiSubmitResult::accepted);
    event::EventBuffer buffer(8);
    queue.drain(100, 128, buffer.view());
    GRAFITE_CHECK(buffer.view().size() == 1);
    GRAFITE_CHECK(buffer.view()[0].frame_offset() == 96);
}
