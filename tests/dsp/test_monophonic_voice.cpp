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
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <vector>

#include "grafite/dsp/envelope.hpp"
#include "grafite/io/engine_audio_processor.hpp"
#include "grafite/io/timed_midi_input.hpp"
#include "monophonic_voice.hpp"

using namespace grafite;
using namespace grafite::dsp;
using namespace grafite::event;
using namespace grafite::io;

namespace {

bool near(double a, double b) { return std::abs(a - b) < 1e-6; }

void push(EventBufferView view, const Event& event)
{
    const bool ok = view.push(event);
    GRAFITE_CHECK(ok);
    (void)ok;
}

void test_notes()
{
    Graph graph;
    auto in = graph.add_event_input("MIDI");
    auto hz = graph.add_audio_output("Hz", 1);
    auto gate = graph.add_audio_output("Gate", 1);
    auto vel = graph.add_audio_output("Velocity", 1);
    auto& notes = graph.add_node<MidiNoteController>();
    graph.connect(in, notes, EventInputIndex{0});
    graph.connect(notes, AudioOutputIndex{0}, hz);
    graph.connect(notes, AudioOutputIndex{1}, gate);
    graph.connect(notes, AudioOutputIndex{2}, vel);
    Engine engine(std::move(graph).compile({48000, 16, 16}));
    auto events = engine.event_input_buffer(in);
    auto p = engine.audio_output_buffer(hz);
    auto g = engine.audio_output_buffer(gate);
    auto v = engine.audio_output_buffer(vel);
    push(events, MidiEvent::make(0, 0x91, 69, 127)); // other channel
    push(events, MidiEvent::make(1, 0x90, 69, 127));
    push(events, MidiEvent::make(3, 0x90, 81, 64));
    push(events, MidiEvent::make(5, 0x90, 81, 0));
    push(events, MidiEvent::make(6, 0x80, 69, 50));
    push(events, MidiEvent::make(7, 0x90, 60, 127));
    push(events, MidiEvent::make(7, 0x90, 60, 90)); // duplicate
    push(events, MidiEvent::make(8, 0x80, 60, 0));
    push(events, MidiEvent::make(9, 0x90, 69, 127));
    push(events, MidiEvent::make(10, 0xb0, 123, 0));
    engine.process(11);
    GRAFITE_CHECK(g(0, 0) == 0 && v(0, 0) == 0);
    GRAFITE_CHECK(p(0, 1) == 440 && g(0, 1) == 1 && v(0, 1) == 1);
    GRAFITE_CHECK(p(0, 3) == 880 && g(0, 3) == 1 && near(v(0, 3), 64.0/127));
    GRAFITE_CHECK(p(0, 5) == 440 && g(0, 5) == 1 && v(0, 5) == 1);
    GRAFITE_CHECK(g(0, 6) == 0 && p(0, 6) == 440 && v(0, 6) == 1);
    GRAFITE_CHECK(g(0, 7) == 1 && near(v(0, 7), 90.0/127));
    GRAFITE_CHECK(g(0, 8) == 0 && g(0, 9) == 1 && g(0, 10) == 0);
    engine.clear_event_inputs();
    engine.process(2);
    GRAFITE_CHECK(g(0, 0) == 0 && p(0, 0) == 440 && v(0, 0) == 1);
    engine.reset();
    engine.process(1);
    GRAFITE_CHECK(g(0, 0) == 0 && v(0, 0) == 0);
}

void test_oscillator()
{
    Graph graph;
    auto in = graph.add_audio_input("Hz", 1);
    auto out = graph.add_audio_output("Sine", 2);
    auto& osc = graph.add_node<OscillatorNode>(2);
    graph.connect(in, osc, AudioInputIndex{0});
    graph.connect(osc, AudioOutputIndex{0}, out);
    Engine engine(std::move(graph).compile({8000, 8, 8}));
    auto f = engine.audio_input_buffer(in);
    auto s = engine.audio_output_buffer(out);
    f(0, 0) = f(0, 1) = 1000;
    engine.process(2);
    GRAFITE_CHECK(s(0, 0) == 0 && near(s(0, 1), std::sqrt(0.5)));
    f(0, 0) = 2000;
    f(0, 1) = std::numeric_limits<Sample>::quiet_NaN();
    f(0, 2) = 2000;
    f(0, 3) = 0;
    engine.process(4);
    GRAFITE_CHECK(near(s(0, 0), 1) && s(0, 1) == 0);
    GRAFITE_CHECK(near(s(0, 2), 0) && near(s(0, 3), -1));
    for (FrameCount i = 0; i < 4; ++i) GRAFITE_CHECK(s(0, i) == s(1, i));
    engine.reset();
    f(0, 0) = 1000;
    engine.process(1);
    GRAFITE_CHECK(s(0, 0) == 0);
}

void test_envelope()
{
    Graph graph;
    auto in = graph.add_audio_input("In", 1);
    auto gate = graph.add_audio_input("Gate", 1);
    auto vel = graph.add_audio_input("Amplitude", 1);
    auto out = graph.add_audio_output("Out", 1);
    auto& env = graph.add_node<EnvelopeNode>(1, AdsrSpec{0.002, 0.002, 0.5, 0.002});
    graph.connect(in, env, AudioInputIndex{0});
    graph.connect(gate, env, AudioInputIndex{1});
    graph.connect(vel, env, AudioInputIndex{2});
    graph.connect(env, AudioOutputIndex{0}, out);
    Engine engine(std::move(graph).compile({1000, 8, 8}));
    auto a = engine.audio_input_buffer(in);
    auto g = engine.audio_input_buffer(gate);
    auto v = engine.audio_input_buffer(vel);
    auto s = engine.audio_output_buffer(out);
    const auto fill = [&](FrameCount n, bool on) {
        for (FrameCount i = 0; i < n; ++i) {
            a(0, i) = 1; g(0, i) = on ? 1 : 0; v(0, i) = 0.5;
        }
    };
    fill(5, true);
    engine.process(5);
    const std::array<double, 5> expected{0.25, 0.5, 0.375, 0.25, 0.25};
    for (FrameCount i = 0; i < 5; ++i) GRAFITE_CHECK(near(s(0, i), expected[i]));
    fill(1, false);
    engine.process(1);
    GRAFITE_CHECK(near(s(0, 0), 0.125));
    fill(1, true); // retrigger from release level (0.25 -> 0.625)
    engine.process(1);
    GRAFITE_CHECK(near(s(0, 0), 0.3125));
    fill(3, false);
    engine.process(3);
    GRAFITE_CHECK(near(s(0, 0), 0.15625) && s(0, 1) == 0 && s(0, 2) == 0);
    engine.reset();
    fill(2, false);
    engine.process(2);
    GRAFITE_CHECK(s(0, 0) == 0 && s(0, 1) == 0);
}

void test_zero_segments()
{
    EnvelopeNode env(1, {0, 0, 0.4, 0});
    env.prepare({1000, 4, 8});
    AudioBuffer in(1, 4), gate(1, 4), amp(1, 4), out(1, 4);
    for (FrameCount i = 0; i < 4; ++i) {
        in.view()(0, i) = 1;
        gate.view()(0, i) = i < 2 ? 1 : 0;
        amp.view()(0, i) = 1;
    }
    const std::array<ConstAudioBufferView, 3> inputs{
        in.view(), gate.view(), amp.view()};
    std::array<AudioBufferView, 1> outputs{out.view()};
    env.process(ProcessContext(4, 0, inputs, outputs, {}, {}));
    GRAFITE_CHECK(near(outputs[0](0, 0), 0.4) && near(outputs[0](0, 1), 0.4));
    GRAFITE_CHECK(outputs[0](0, 2) == 0 && outputs[0](0, 3) == 0);
}

std::vector<Sample> render(const std::vector<FrameCount>& blocks)
{
    Graph graph;
    auto in = graph.add_event_input("MIDI");
    auto out = graph.add_audio_output("Stereo", 2);
    examples::connect_monophonic_voice(graph, in, out, 0, 0.1,
                                      {0, 0, 1, 0.002});
    Engine engine(std::move(graph).compile({8000, 32, 16}));
    ProcessingClock clock(8000);
    EventIngress ingress(engine);
    ingress.attach_clock(clock);
    auto& queue = ingress.add_input(in, 16);
    TimedMidiInput midi(clock, queue, 0);
    clock.publish(1000000000, 0);
    const std::array<std::uint8_t, 3> on{0x90, 69, 127};
    const std::array<std::uint8_t, 3> off{0x90, 69, 0};
    const auto first = midi.submit(1000250000, on); // frame 2
    const auto last = midi.submit(1001250000, off); // frame 10
    GRAFITE_CHECK(first == MidiSubmitResult::accepted && last == MidiSubmitResult::accepted);
    EngineAudioProcessor adapter(engine, {}, {out}, &ingress);
    AudioBuffer buffer(2, 32);
    std::array<AudioBufferView, 1> outputs{buffer.view()};
    std::vector<Sample> result;
    for (const auto n : blocks) {
        adapter.process({}, outputs, n);
        for (FrameCount i = 0; i < n; ++i) {
            GRAFITE_CHECK(outputs[0](0, i) == outputs[0](1, i));
            result.push_back(outputs[0](0, i));
        }
    }
    GRAFITE_CHECK(queue.stats().delivered == 2 && queue.stats().late == 0);
    GRAFITE_CHECK(queue.stats().dropped == 0);
    GRAFITE_CHECK(engine.frame_position() == result.size());
    return result;
}

void test_voice()
{
    const auto a = render({32});
    const auto b = render({1, 3, 0, 6, 8, 14});
    GRAFITE_CHECK(a == b);
    GRAFITE_CHECK(a[0] == 0 && a[1] == 0);
    for (unsigned i = 2; i < 10; ++i) {
        GRAFITE_CHECK(near(a[i], 0.1 * std::sin(2 * std::numbers::pi_v<double> *
                                       440.0 * i / 8000.0)));
    }
    GRAFITE_CHECK(near(a[10], 0.1 * 15.0 / 16.0 *
        std::sin(2 * std::numbers::pi_v<double> * 440.0 * 10 / 8000.0)));
    for (unsigned i = 25; i < 32; ++i) GRAFITE_CHECK(a[i] == 0);
}

}  // namespace

int main()
{
    test_notes();
    test_oscillator();
    test_envelope();
    test_zero_segments();
    test_voice();
}
