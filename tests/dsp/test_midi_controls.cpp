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

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "grafite/core/engine.hpp"
#include "grafite/core/graph.hpp"
#include "grafite/dsp/midi_note_controller.hpp"
#include "monophonic_voice.hpp"
#include "grafite/io/engine_audio_processor.hpp"
#include "grafite/io/timed_midi_input.hpp"

using namespace grafite;
using namespace grafite::dsp;
using namespace grafite::event;

namespace {

using Controls = std::array<Sample, 7>;

void push(EventBufferView view, const Event& e)
{
    const bool ok = view.push(e);
    GRAFITE_CHECK(ok); (void)ok;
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

std::vector<Controls> render(FrameCount block, double range,
                             bool articulated = false)
{
    Graph graph;
    auto in = graph.add_event_input("MIDI");
    auto& node = graph.add_node<MidiNoteController>(0, range, 0,
        articulated ? std::optional<MidiArticulationSpec>{MidiArticulationSpec{}} :
                      std::nullopt);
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
        GRAFITE_CHECK(engine.audio_output_buffer(ids[j])(0, 0) == 1);
    }

    // Engine::reset resets node state and timeline, not external input
    // buffers. Explicitly clear the previous block's MIDI events to
    // avoid replaying them at offset zero after reset.
    engine.reset();
    GRAFITE_CHECK(engine.frame_position() == 0);
    engine.clear_event_inputs();
    engine.process(1);
    GRAFITE_CHECK(engine.audio_output_buffer(ids[0])(0, 0) == 440);
    for (std::size_t j = 1; j < ids.size(); ++j) {
        GRAFITE_CHECK(engine.audio_output_buffer(ids[j])(0, 0) == 0);
    }
    return result;
}

void test_controller()
{
    const auto a = render(24, 2);
    GRAFITE_CHECK(a == render(7, 2));
    GRAFITE_CHECK(a == render(7, 2, true));
    GRAFITE_CHECK(a[0][0] == 440 && a[0][1] == 1 && a[0][2] == 1);
    GRAFITE_CHECK(std::abs(a[1][0] - 440 * std::exp2(2.0 / 12)) < 0.001);
    GRAFITE_CHECK(std::abs(a[2][0] - 440 * std::exp2(-2.0 / 12)) < 0.001);
    GRAFITE_CHECK(a[1][4] == 1 && a[2][4] == -1 && a[3][4] == 0);
    GRAFITE_CHECK(a[3][0] == 440 && a[4][3] == 1);
    GRAFITE_CHECK(a[7][0] == 880 && a[7][1] == 1 && a[7][5] == 1);
    GRAFITE_CHECK(a[8][0] == 440 && a[8][1] == 1 && a[8][5] == 0);
    GRAFITE_CHECK(a[10][1] == 1 && a[10][5] == 1);
    GRAFITE_CHECK(a[11][1] == 0 && a[11][3] == 0 && a[11][5] == 0);
    GRAFITE_CHECK(a[13][1] == 1 && a[13][6] == 0);
    GRAFITE_CHECK(a[14][1] == 0 && a[14][2] == 0 && a[14][6] == 1);
    GRAFITE_CHECK(a[15][1] == 1 && a[15][6] == 0);
    GRAFITE_CHECK(a[16][0] == 440 && a[16][1] == 1 && a[16][6] == 1);
    GRAFITE_CHECK(a[17][1] == 0 && a[17][2] == 1 && a[17][6] == 0);
    GRAFITE_CHECK(a[18][0] > 440 && a[19][0] == 440);
    GRAFITE_CHECK(a[20][2] == 0 && a[20][6] == 1 && a[21][6] == 0);
    const auto octave = render(11, 12);
    GRAFITE_CHECK(octave[1][0] == 880 && octave[2][0] == 220);
    GRAFITE_CHECK(render(9, 0)[1][0] == 440);
}

std::vector<Controls> articulation(FrameCount block, double mode)
{
    Graph graph;
    auto midi = graph.add_event_input("MIDI");
    auto parameters = graph.add_event_input("Parameters");
    auto& node = graph.add_node<MidiNoteController>(0, 2, 0,
        MidiArticulationSpec{0.004, 0, mode});
    graph.connect(midi, node, EventInputIndex{0});
    graph.connect(parameters, node, EventInputIndex{1});
    std::array<GraphAudioOutputId, 7> ids{};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        ids[i] = graph.add_audio_output("CV" + std::to_string(i), 1);
        graph.connect(node, AudioOutputIndex{i}, ids[i]);
    }
    const std::vector<Message> notes{
        {0, 0x90, 69, 100}, {2, 0x90, 81, 127},
        {7, 0x80, 81, 0}, {8, 0xe0, 127, 127},
        {9, 0xe0, 0, 64}, {11, 0x80, 69, 0},
        {13, 0x90, 81, 127}, {15, 0xb0, 120, 0},
        {16, 0x90, 69, 127}, {18, 0x90, 81, 100},
        {21, 0xb0, 64, 127}, {22, 0x80, 81, 0},
        {23, 0xb0, 64, 0}, {26, 0xb0, 120, 0}
    };
    const std::vector<Event> score{
        ParameterEvent::make(3, MidiNoteController::priority_id, 1),
        ParameterEvent::make(5, MidiNoteController::priority_id, 2),
        ParameterEvent::make(6, MidiNoteController::priority_id, 1.5),
        ParameterEvent::make(19, MidiNoteController::priority_id, 1),
        ParameterEvent::make(20, MidiNoteController::priority_id, 2),
        ParameterEvent::make(24, MidiNoteController::glide_id, 0)
    };
    Engine engine(std::move(graph).compile({1000, 32, 32}));
    std::vector<Controls> result;
    for (FrameIndex pos = 0; pos < 28;) {
        const auto n = std::min<FrameCount>(block, 28 - pos);
        engine.clear_event_inputs();
        for (const auto& m : notes)
            if (m.frame >= pos && m.frame < pos+n)
                push(engine.event_input_buffer(midi),
                     MidiEvent::make(m.frame-pos, m.status, m.a, m.b));
        for (const auto& e : score)
            if (e.frame_offset() >= pos && e.frame_offset() < pos+n)
                push(engine.event_input_buffer(parameters),
                     e.with_frame_offset(e.frame_offset()-pos));
        engine.process(n);
        for (FrameCount i = 0; i < n; ++i) {
            Controls row{};
            for (std::size_t j = 0; j < ids.size(); ++j)
                row[j] = engine.audio_output_buffer(ids[j])(0, i);
            result.push_back(row);
        }
        pos += n;
    }
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{1}, MidiNoteController::glide_id) == 0);
    engine.reset();
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{1}, MidiNoteController::glide_id) == 0.004);
    return result;
}

void test_articulation()
{
    const auto a = articulation(32, 0);
    GRAFITE_CHECK(a == articulation(7, 0) && a == articulation(1, 0));
    const auto b = articulation(32, 1);
    GRAFITE_CHECK(b == articulation(5, 1));
    GRAFITE_CHECK(a[0][0] == 440 && a[2][0] == 550);
    GRAFITE_CHECK_NEAR(a[3][0], 522.5, 1e-4);
    GRAFITE_CHECK(a[3][2] == static_cast<Sample>(100)/127);
    GRAFITE_CHECK_NEAR(a[4][0], 495, 1e-4);
    GRAFITE_CHECK(a[5][2] == 1 && a[6][2] == 1);
    GRAFITE_CHECK(a[7][1] == 1 && a[8][0] > a[9][0]);
    GRAFITE_CHECK(a[11][0] == 440 && a[11][1] == 0);
    GRAFITE_CHECK(a[13][0] == 880 && b[13][0] == 550);
    GRAFITE_CHECK(a[15][6] == 1 && b[15][6] == 1);
    GRAFITE_CHECK(a[16][0] == 440 && b[16][0] == 440);
    GRAFITE_CHECK(a[22][5] == 1 && a[22][1] == 1);
    GRAFITE_CHECK(a[23][5] == 0 && a[23][1] == 1);
    GRAFITE_CHECK(a[26][1] == 0 && a[26][6] == 1);
}

using TriggerControls = std::array<Sample, 3>; // gate, kill, retrigger

std::vector<TriggerControls> retriggers(FrameCount block, double policy)
{
    Graph g;
    const auto midi = g.add_event_input("MIDI");
    const auto control = g.add_event_input("Parameters");
    auto& node = g.add_node<MidiNoteController>(0, 2, 0,
        MidiArticulationSpec{0, 2, 0, policy});
    g.connect(midi, node, EventInputIndex{0});
    g.connect(control, node, EventInputIndex{1});
    std::array<GraphAudioOutputId, 3> ids{};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        ids[i] = g.add_audio_output("CV" + std::to_string(i), 1);
        g.connect(node, AudioOutputIndex{std::array<std::size_t, 3>{1, 6, 7}[i]}, ids[i]);
    }
    const std::vector<Message> score{
        {0, 0x90, 69, 100}, {1, 0x90, 81, 100},
        {2, 0x90, 57, 100}, {3, 0x90, 81, 100},
        {4, 0x80, 81, 0}, {5, 0xb0, 64, 127}, {5, 0x80, 69, 0},
        {7, 0xb0, 64, 0}, {8, 0x90, 57, 100}, {9, 0x91, 100, 100},
        {10, 0x80, 57, 0}, {11, 0x90, 69, 100},
        {12, 0x80, 69, 0}, {12, 0x90, 81, 100},
        {13, 0xb0, 120, 0}, {13, 0x90, 57, 100},
        {14, 0xb0, 120, 0}, {15, 0x90, 69, 100},
        {16, 0x90, 81, 100}, {16, 0x80, 81, 0},
        {17, 0x90, 69, 100}, {18, 0x90, 69, 100}
    };
    const std::vector<Event> parameters{
        ParameterEvent::make(6, MidiNoteController::priority_id, 1),
        ParameterEvent::make(9, MidiNoteController::retrigger_id, 1.5),
        ParameterEvent::make(18, MidiNoteController::retrigger_id, 0)
    };
    Engine engine(std::move(g).compile({1000, 32, 32}));
    std::vector<TriggerControls> result;
    for (FrameCount pos = 0; pos < 20;) {
        const auto n = std::min(block, 20 - pos);
        engine.clear_event_inputs();
        for (auto m : score)
            if (m.frame >= pos && m.frame < pos + n)
                push(engine.event_input_buffer(midi),
                     MidiEvent::make(m.frame - pos, m.status, m.a, m.b));
        for (const auto& e : parameters)
            if (e.frame_offset() >= pos && e.frame_offset() < pos + n)
                push(engine.event_input_buffer(control),
                     e.with_frame_offset(e.frame_offset() - pos));
        engine.process(n);
        for (FrameCount i = 0; i < n; ++i)
            result.push_back({engine.audio_output_buffer(ids[0])(0, i),
                              engine.audio_output_buffer(ids[1])(0, i),
                              engine.audio_output_buffer(ids[2])(0, i)});
        pos += n;
    }
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{1},
                  MidiNoteController::retrigger_id) == 0);
    engine.reset();
    GRAFITE_CHECK(node.parameter_target(EventInputIndex{1},
                  MidiNoteController::retrigger_id) == policy);
    return result;
}

void test_retriggers()
{
    const auto legato = retriggers(32, 0);
    const auto note_on = retriggers(32, 1);
    const auto selection = retriggers(32, 2);
    for (unsigned policy = 0; policy < 3; ++policy) {
        const auto& actual = policy == 0 ? legato : policy == 1 ? note_on : selection;
        GRAFITE_CHECK(actual == retriggers(1, policy));
        GRAFITE_CHECK(actual == retriggers(7, policy));
        for (std::size_t i = 0; i < actual.size(); ++i) {
            const bool gate = i != 10 && i != 14;
            const bool kill = i == 13 || i == 14;
            const bool attack = i == 1 || i == 3 || i == 8 || i == 12 || i == 17;
            const bool change = i == 4 || i == 6;
            GRAFITE_CHECK(actual[i][0] == gate && actual[i][1] == kill);
            GRAFITE_CHECK(actual[i][2] == (policy && (attack || (policy == 2 && change))));
        }
    }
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
            GRAFITE_CHECK(std::isfinite(signal(0, i)) && signal(0, i) == signal(1, i));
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
    GRAFITE_CHECK(mod == voice(17, Modulation::wheel));
    double diff = 0;
    for (std::size_t i = 0; i < mod.size(); ++i) {
        if (i < 100) GRAFITE_CHECK(mod[i] == dry[i]);
        if (i >= 500) GRAFITE_CHECK(mod[i] == 0 && dry[i] == 0);
        if (i >= 101 && i < 300) diff += std::abs(mod[i] - dry[i]);
    }
    GRAFITE_CHECK(diff > 0.01);
    GRAFITE_CHECK(std::abs(mod[499]) > 1e-5 || std::abs(mod[498]) > 1e-5);
}

void test_scheduled_release()
{
    Graph g;
    const auto in = g.add_event_input("MIDI");
    const auto out = g.add_audio_output("Stereo", 2);
    const auto voice = examples::connect_monophonic_voice(g, in, out);
    const auto gate = g.add_audio_output("Gate", 1);
    const auto pitch = g.add_audio_output("Pitch", 1);
    const auto idle = g.add_audio_output("Idle", 1);
    g.connect(voice.notes, AudioOutputIndex{1}, gate);
    g.connect(voice.notes, AudioOutputIndex{0}, pitch);
    g.connect(voice.envelope, AudioOutputIndex{1}, idle);
    Engine engine(std::move(g).compile({48000, 512, 256}));
    io::EventIngress ingress(engine);
    auto& q = ingress.add_input(in, 16);
    io::ProcessingClock clock(48000);
    clock.publish(1000000000, 0);
    io::TimedMidiInput timed(clock, q, 0);
    const auto send = [&](std::uint64_t ms, std::uint8_t note,
                          std::uint8_t velocity) {
        const std::array<std::uint8_t, 3> message{0x90, note, velocity};
        if (timed.submit(1000000000 + ms * 1000000, message) !=
            io::MidiSubmitResult::accepted)
            throw std::runtime_error("Test event not accepted");
    };
    send(10, 69, 100);
    send(40, 81, 100);
    send(70, 81, 0);
    send(100, 69, 0);
    io::EngineAudioProcessor adapter(engine, {}, {out}, &ingress);
    AudioBuffer audio(2, 512);
    std::array<AudioBufferView, 1> outputs{audio.view()};
    const auto gate_cv = engine.audio_output_buffer(gate);
    const auto pitch_cv = engine.audio_output_buffer(pitch);
    const auto idle_cv = engine.audio_output_buffer(idle);
    for (FrameIndex pos = 0; pos < 16384; pos += 512) {
        adapter.process({}, outputs, 512);
        for (FrameCount i = 0; i < 512; ++i) {
            const auto frame = pos + i;
            const auto expected_gate = frame >= 480 && frame < 4800;
            const auto expected_pitch = frame >= 1920 && frame < 3360
                ? 880 : 440;
            if (gate_cv(0, i) != expected_gate ||
                pitch_cv(0, i) != expected_pitch ||
                (frame >= 12000 && (idle_cv(0, i) != 1 ||
                                   audio(0, i) != 0 || audio(1, i) != 0)))
                throw std::runtime_error("Incorrect scheduled mono release");
        }
    }
    if (q.stats().delivered != 4 || q.stats().late || q.stats().dropped)
        throw std::runtime_error("Incorrect event delivery");
}

}  // namespace

int main()
{
    test_controller();
    test_articulation();
    test_retriggers();
    test_voice();
    test_scheduled_release();
}
