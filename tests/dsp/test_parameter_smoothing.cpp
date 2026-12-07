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
#include <cmath>
#include <stdexcept>
#include <vector>

#include "grafite/core/engine.hpp"
#include "grafite/dsp/adsr.hpp"
#include "grafite/dsp/gain.hpp"
#include "grafite/dsp/midi_note_controller.hpp"
#include "grafite/dsp/polyphonic_voice.hpp"

using namespace grafite;
using namespace grafite::dsp;
using event::ParameterEvent;
using event::MidiEvent;

namespace {

void near(double actual, double expected)
{
    GRAFITE_CHECK(std::abs(actual - expected) < 1e-6);
}

void test_ramp()
{
    ParameterSmoother ramp(0.004);
    ramp.prepare(1000);
    ramp.reset(0);
    ramp.set_target(1);
    near(ramp.next(), 0.25);
    ramp.set_target(1);
    near(ramp.next(), 0.5);
    ramp.set_target(0);
    near(ramp.next(), 0.375);
    near(ramp.next(), 0.25);
    near(ramp.next(), 0.125);
    near(ramp.next(), 0);
    ramp.reset(0.8);
    near(ramp.next(), 0.8);
    ParameterSmoother disabled;
    disabled.prepare(1000);
    disabled.set_target(0.7);
    near(disabled.next(), 0.7);
}

void fill(Engine& engine, GraphEventInputId port,
          const std::vector<event::Event>& score, FrameCount pos, FrameCount n)
{
    for (const auto& e : score)
        if (e.frame_offset() >= pos && e.frame_offset() < pos + n)
            GRAFITE_CHECK(engine.event_input_buffer(port).push(
                e.with_frame_offset(e.frame_offset() - pos)));
}

std::vector<Sample> gain_render(FrameCount block)
{
    Graph g;
    auto input = g.add_audio_input("In", 1);
    auto output = g.add_audio_output("Out", 1);
    auto control = g.add_event_input("Gain");
    auto& node = g.add_node<GainNode>(1, 0, 0.004);
    g.connect(input, node, AudioInputIndex{0});
    g.connect(control, node, EventInputIndex{0});
    g.connect(node, AudioOutputIndex{0}, output);
    Engine engine(std::move(g).compile({1000, 16, 16}));
    const auto a = engine.audio_input_buffer(input);
    const auto o = engine.audio_output_buffer(output);
    const std::vector<event::Event> score{
        ParameterEvent::make(1, GainNode::gain_id, 1),
        ParameterEvent::make(2, GainNode::gain_id, 1),
        ParameterEvent::make(3, GainNode::gain_id, -1),
        ParameterEvent::make(5, GainNode::gain_id, 0),
        ParameterEvent::make_initial(7, GainNode::gain_id, 0.5)
    };
    std::vector<Sample> result;
    for (FrameCount pos = 0; pos < 10;) {
        const auto n = std::min(block, 10 - pos);
        engine.clear_event_inputs();
        fill(engine, control, score, pos, n);
        for (FrameCount j = 0; j < n; ++j) a(0, j) = 1;
        engine.process(n);
        for (FrameCount j = 0; j < n; ++j) result.push_back(o(0, j));
        pos += n;
    }
    engine.clear_event_inputs();
    engine.reset();
    a(0, 0) = 1;
    engine.process(1);
    near(o(0, 0), 0);
    return result;
}

void test_velocity()
{
    Graph g;
    auto midi = g.add_event_input("MIDI");
    auto out = g.add_audio_output("Velocity", 1);
    auto& node = g.add_node<MidiNoteController>(0, 2, 0.004);
    g.connect(midi, node, EventInputIndex{0});
    g.connect(node, AudioOutputIndex{2}, out);
    Engine engine(std::move(g).compile({1000, 16, 16}));
    auto events = engine.event_input_buffer(midi);
    GRAFITE_CHECK(events.push(MidiEvent::make(0, 0x90, 60, 127)));
    GRAFITE_CHECK(events.push(MidiEvent::make(1, 0x90, 64, 63)));
    GRAFITE_CHECK(events.push(MidiEvent::make(5, 0x80, 64, 0)));
    GRAFITE_CHECK(events.push(MidiEvent::make(9, 0xb0, 120, 0)));
    engine.process(10);
    auto a = engine.audio_output_buffer(out);
    const double v = 63.0 / 127;
    near(a(0,0), 1);
    near(a(0,1), 1 + (v - 1) / 4);
    near(a(0,4), v);
    near(a(0,5), v + (1 - v) / 4);
    near(a(0,8), 1);
    near(a(0,9), 0);
}

std::vector<Sample> poly_render(FrameCount block)
{
    Graph g;
    auto midi = g.add_event_input("MIDI");
    auto control = g.add_event_input("Patch");
    auto output = g.add_audio_output("Audio", 1);
    constexpr ParameterId level{10};
    std::vector<VoiceParameterBus> buses{{"Level", {
        {{level, "level", "Level", "ratio", 0, 4, 1}, GainNode::gain_id}
    }}};
    auto& poly = g.add_node<PolyphonicVoiceNode>(
        [](Graph& child, const VoiceGraphPorts& ports) {
            auto& gain = child.add_node<GainNode>(1, 1, 0.004);
            auto& env = child.add_node<AdsrNode>(AdsrSpec{0, 0, 1, 0.004});
            child.connect(ports.gate, env, AudioInputIndex{0});
            child.connect(env, AudioOutputIndex{0}, gain, AudioInputIndex{0});
            child.connect(gain, AudioOutputIndex{0}, ports.audio);
            child.connect(env, AudioOutputIndex{1}, ports.complete);
            child.connect(ports.parameters.at(0), gain, EventInputIndex{0});
        }, 2, 1, 0, 1, 2, std::move(buses), 0.004);
    g.connect(midi, poly, PolyphonicVoiceNode::midi_input);
    g.connect(control, poly, PolyphonicVoiceNode::parameter_input);
    g.connect(poly, AudioOutputIndex{0}, output);
    Engine engine(std::move(g).compile({1000, 16, 16}));
    const std::vector<event::Event> notes{
        MidiEvent::make(1, 0x90, 60, 127),
        MidiEvent::make(4, 0x90, 64, 127),
        MidiEvent::make(7, 0x90, 67, 127),
        MidiEvent::make(9, 0xb0, 120, 0),
        MidiEvent::make(10, 0x90, 69, 127)
    };
    const std::vector<event::Event> patch{
        ParameterEvent::make(0, level, 0.5),
        ParameterEvent::make(2, level, 1),
        ParameterEvent::make(3, level, 1),
        ParameterEvent::make(6, PolyphonicVoiceNode::master_gain_id, 0.5)
    };
    const auto o = engine.audio_output_buffer(output);
    std::vector<Sample> result;
    for (FrameCount pos = 0; pos < 12;) {
        const auto n = std::min(block, 12 - pos);
        engine.clear_event_inputs();
        fill(engine, midi, notes, pos, n);
        fill(engine, control, patch, pos, n);
        engine.process(n);
        for (FrameCount j = 0; j < n; ++j) result.push_back(o(0,j));
        pos += n;
    }
    GRAFITE_CHECK(poly.allocator().stats().steals == 1);
    return result;
}

}  // namespace

int main()
{
    test_ramp();
    const std::vector<Sample> expected{0, .25F, .5F, .75F, 1,
                                       .75F, .5F, .5F, .5F, .5F};
    GRAFITE_CHECK(gain_render(16) == expected);
    GRAFITE_CHECK(gain_render(3) == expected);
    GRAFITE_CHECK(gain_render(1) == expected);
    test_velocity();
    const std::vector<Sample> poly_expected{0, .25F, .3125F, .375F,
        .9375F, 1, .875F, .75F, .625F, 0, .25F, .25F};
    GRAFITE_CHECK(poly_render(16) == poly_expected);
    GRAFITE_CHECK(poly_render(3) == poly_expected);
    GRAFITE_CHECK(poly_render(1) == poly_expected);
    near(voice_mix_divisor(VoiceMix::capacity, 16), 16);
    near(voice_mix_divisor(VoiceMix::root_capacity, 16), 4);
    near(voice_mix_divisor(VoiceMix::unity, 16), 1);
    const auto e = ParameterEvent::make_initial(2, GainNode::gain_id, .5);
    const auto decoded = ParameterEvent::decode(e.with_frame_offset(0));
    GRAFITE_CHECK(decoded && decoded->initialize && decoded->value == .5);
}
