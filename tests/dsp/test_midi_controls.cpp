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

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <string>
#include <vector>

#include "grafite/core/engine.hpp"
#include "grafite/core/graph.hpp"
#include "grafite/dsp/midi_note_controller.hpp"
#include "monophonic_voice.hpp"

using namespace grafite;
using namespace grafite::dsp;
using namespace grafite::event;

namespace {

using Controls = std::array<Sample, 7>;

void push(EventBufferView view, const Event& e)
{
    const bool ok = view.push(e);
    assert(ok); (void)ok;
}

struct Message {
    FrameIndex frame;
    std::uint8_t status, a, b;
};

const std::vector<Message> messages{
    {0, 0x90, 69, 127},
    {1, 0xe0, 127, 127}, // upper bend
    {2, 0xe0, 0, 0}, // lower bend
    {3, 0xe0, 0, 64}, // center
    {4, 0xb0, 1, 127},
    {5, 0xb0, 64, 127},
    {6, 0x90, 81, 64},
    {7, 0x90, 81, 0}, // sustain holds latest released note
    {8, 0xb0, 64, 0}, // return to still pressed A4
    {9, 0xb0, 64, 64},
    {10, 0xb0, 123, 0}, // all notes off respects pedal
    {11, 0xb0, 121, 0}, // reset controls, releases pedal
    {12, 0x90, 69, 100},
    {13, 0xb1, 120, 0}, // other channel ignored
    {14, 0xb0, 120, 0},
    {15, 0x90, 81, 127},
    {16, 0xb0, 120, 0},
    {16, 0x90, 69, 127}, // same-sample new note after panic
    {17, 0x80, 69, 0},
    {18, 0xe0, 127, 127}, // bend affects release tail
    {19, 0xb0, 121, 0},
    {20, 0xb0, 120, 0}
};

std::vector<Controls> render(FrameCount block, double range)
{
    Graph graph;
    auto in = graph.add_event_input("MIDI");
    auto& node = graph.add_node<MidiNoteController>(0, range);
    graph.connect(in, node, EventInputIndex{0});
    std::array<GraphAudioOutputId, 7> ids{};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        ids[i] = graph.add_audio_output("CV" + std::to_string(i), 1);
        graph.connect(node, AudioOutputIndex{i}, ids[i]);
    }
    Engine engine(std::move(graph).compile({48000, 32, 32}));
    std::vector<Controls> result;
    for (FrameIndex pos = 0; pos < 24;) {
        const FrameCount n = std::min<FrameCount>(block, 24 - pos);
        engine.clear_event_inputs();
        auto events = engine.event_input_buffer(in);
        for (auto m : messages) {
            if (m.frame >= pos && m.frame < pos + n) {
                push(events, MidiEvent::make(m.frame - pos, m.status, m.a, m.b));
            }
        }
        engine.process(n);
        for (FrameCount i = 0; i < n; ++i) {
            Controls row{};
            for (std::size_t j = 0; j < ids.size(); ++j) {
                row[j] = engine.audio_output_buffer(ids[j])(0, i);
            }
            result.push_back(row);
        }
        pos += n;
    }
    // Exercise reset from a genuinely non-default controller state.
    engine.clear_event_inputs();
    auto dirty = engine.event_input_buffer(in);
    push(dirty, MidiEvent::make(0, 0x90, 81, 127));
    push(dirty, MidiEvent::make(0, 0xb0, 1, 127));
    push(dirty, MidiEvent::make(0, 0xb0, 64, 127));
    push(dirty, MidiEvent::make(0, 0xe0, 127, 127));
    engine.process(1);
    for (std::size_t j = 1; j <= 5; ++j) {
        assert(engine.audio_output_buffer(ids[j])(0, 0) == 1);
    }

    // Engine::reset resets node state and timeline, not external input
    // buffers. Explicitly clear the previous block's MIDI events to
    // avoid replaying them at offset zero after reset.
    engine.reset();
    assert(engine.frame_position() == 0);
    engine.clear_event_inputs();
    engine.process(1);
    assert(engine.audio_output_buffer(ids[0])(0, 0) == 440);
    for (std::size_t j = 1; j < ids.size(); ++j) {
        assert(engine.audio_output_buffer(ids[j])(0, 0) == 0);
    }
    return result;
}

void test_controller()
{
    const auto a = render(24, 2);
    assert(a == render(7, 2));
    assert(a[0][0] == 440 && a[0][1] == 1 && a[0][2] == 1);
    assert(std::abs(a[1][0] - 440 * std::exp2(2.0 / 12)) < 0.001);
    assert(std::abs(a[2][0] - 440 * std::exp2(-2.0 / 12)) < 0.001);
    assert(a[1][4] == 1 && a[2][4] == -1 && a[3][4] == 0);
    assert(a[3][0] == 440 && a[4][3] == 1);
    assert(a[7][0] == 880 && a[7][1] == 1 && a[7][5] == 1);
    assert(a[8][0] == 440 && a[8][1] == 1 && a[8][5] == 0);
    assert(a[10][1] == 1 && a[10][5] == 1);
    assert(a[11][1] == 0 && a[11][3] == 0 && a[11][5] == 0);
    assert(a[13][1] == 1 && a[13][6] == 0);
    assert(a[14][1] == 0 && a[14][2] == 0 && a[14][6] == 1);
    assert(a[15][1] == 1 && a[15][6] == 0);
    assert(a[16][0] == 440 && a[16][1] == 1 && a[16][6] == 1);
    assert(a[17][1] == 0 && a[17][2] == 1 && a[17][6] == 0);
    assert(a[18][0] > 440 && a[19][0] == 440);
    assert(a[20][2] == 0 && a[20][6] == 1 && a[21][6] == 0);
    const auto octave = render(11, 12);
    assert(octave[1][0] == 880 && octave[2][0] == 220);
    assert(render(9, 0)[1][0] == 440);
}

std::vector<Sample> voice(FrameCount block, examples::Modulation mode)
{
    Graph g;
    const auto in = g.add_event_input("MIDI");
    const auto out = g.add_audio_output("Stereo", 2);
    examples::connect_monophonic_voice(g, in, out, 0, 0.1,
        {0.002, 0, 1, 0.2}, Waveform::sine, std::nullopt, mode);
    Engine engine(std::move(g).compile({8000, 64, 16}));
    auto signal = engine.audio_output_buffer(out);
    const std::array<Message, 5> events{{
        {0, 0x90, 69, 127}, {100, 0xb0, 1, 127},
        {300, 0xb0, 1, 0}, {400, 0x80, 69, 0},
        {500, 0xb0, 120, 0}
    }};
    std::vector<Sample> result;
    for (FrameIndex pos = 0; pos < 640;) {
        const auto n = std::min<FrameCount>(block, 640 - pos);
        engine.clear_event_inputs();
        auto input = engine.event_input_buffer(in);
        for (auto m : events) {
            if (m.frame >= pos && m.frame < pos + n) {
                push(input, MidiEvent::make(m.frame - pos, m.status, m.a, m.b));
            }
        }
        engine.process(n);
        for (FrameCount i = 0; i < n; ++i) {
            assert(std::isfinite(signal(0, i)) && signal(0, i) == signal(1, i));
            result.push_back(signal(0, i));
        }
        pos += n;
    }
    return result;
}

void test_voice()
{
    using examples::Modulation;
    const auto dry = voice(64, Modulation::off);
    const auto mod = voice(64, Modulation::wheel);
    assert(mod == voice(17, Modulation::wheel));
    double diff = 0;
    for (std::size_t i = 0; i < mod.size(); ++i) {
        if (i < 100) assert(mod[i] == dry[i]);
        if (i >= 500) assert(mod[i] == 0 && dry[i] == 0);
        if (i >= 101 && i < 300) diff += std::abs(mod[i] - dry[i]);
    }
    assert(diff > 0.01);
    assert(std::abs(mod[499]) > 1e-5 || std::abs(mod[498]) > 1e-5);
}

}  // namespace

int main()
{
    test_controller();
    test_voice();
}
