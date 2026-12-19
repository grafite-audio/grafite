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
#include <stdexcept>
#include <vector>

#include "grafite/core/engine.hpp"
#include "grafite/dsp/gain.hpp"
#include "grafite/io/engine_audio_processor.hpp"
#include "polyphonic_synth_voice.hpp"

using namespace grafite;
using namespace grafite::dsp;
using event::MidiEvent;
using event::ParameterEvent;

namespace {

constexpr ParameterId level_id{10};
constexpr ParameterId master = PolyphonicVoiceNode::master_gain_id;

std::vector<VoiceParameterBus> buses()
{
    return {{"Level", {{{level_id, "level", "Level", "ratio", 0, 4, 1},
                        GainNode::gain_id}}}};
}

// Gate times gain: an exact voice for checking routing and reset semantics.
void make_voice(Graph& child, const VoiceGraphPorts& ports)
{
    auto& gain = child.add_node<GainNode>(1);
    auto& envelope = child.add_node<AdsrNode>(AdsrSpec{0, 0, 1, 0.004});
    child.connect(ports.gate, envelope, AudioInputIndex{0});
    child.connect(envelope, AudioOutputIndex{0}, gain, AudioInputIndex{0});
    child.connect(gain, AudioOutputIndex{0}, ports.audio);
    child.connect(envelope, AudioOutputIndex{1}, ports.complete);
    child.connect(ports.parameters.at(0), gain, EventInputIndex{0});
}

std::vector<Sample> render(FrameCount block)
{
    Graph graph;
    auto midi = graph.add_event_input("MIDI");
    auto control = graph.add_event_input("Control");
    auto output = graph.add_audio_output("Audio", 1);
    auto& poly = graph.add_node<PolyphonicVoiceNode>(
        make_voice, 2, 1, 0, 1, 2, buses());
    graph.connect(midi, poly, PolyphonicVoiceNode::midi_input);
    graph.connect(control, poly, PolyphonicVoiceNode::parameter_input);
    graph.connect(poly, AudioOutputIndex{0}, output);
    for (const auto& d : poly.parameter_descriptors(
            PolyphonicVoiceNode::parameter_input)) graph.expose_parameter(control, d);
    Engine engine(std::move(graph).compile({1000, 16, 16}));
    GRAFITE_CHECK(engine.graph().parameters().size() == 2);
    io::EventIngress ingress(engine);
    auto& m = ingress.add_input(midi, 32);
    auto& c = ingress.add_input(control, 32);
    const auto note = [&](FrameIndex pos, unsigned status, unsigned pitch, unsigned vel) {
        if (m.submit(pos, MidiEvent::make(0, status, pitch, vel)) !=
            event::SubmitResult::accepted) throw std::runtime_error("MIDI submit");
    };
    const auto param = [&](FrameIndex pos, ParameterId id, double value) {
        if (c.submit(pos, ParameterEvent::make(0, id, value)) !=
            event::SubmitResult::accepted) throw std::runtime_error("Parameter submit");
    };
    param(0, level_id, 0.5); // update while all idle
    note(1, 0x90, 60, 127);
    note(2, 0x90, 62, 127);
    param(3, level_id, 2);   // both active
    param(3, level_id, 1);   // same-offset last valid wins
    param(3, level_id, 5);   // rejected
    note(4, 0x80, 60, 0);    // releasing
    param(5, level_id, 0.5); // both active/releasing
    note(6, 0x90, 64, 127);  // steal releasing, replay
    param(6, master, 0.5);
    note(7, 0x90, 65, 127);  // steal active
    note(8, 0x80, 62, 0);    // stale release
    param(8, {99}, 0);       // unknown
    note(9, 0xb0, 120, 0);   // kill but preserve parameters
    note(10, 0x90, 67, 127);
    note(11, 0xb0, 121, 0);  // reset MIDI controllers, not patch
    io::EngineAudioProcessor adapter(engine, {}, {output}, &ingress);
    AudioBuffer dest(1, 16);
    std::array<AudioBufferView, 1> outputs{dest.view()};
    std::vector<Sample> result;
    for (FrameCount pos = 0; pos < 12;) {
        const auto count = std::min(block, 12 - pos);
        adapter.process({}, outputs, count);
        for (FrameCount i = 0; i < count; ++i) result.push_back(dest(0, i));
        pos += count;
    }
    GRAFITE_CHECK(poly.parameter_value(0) == 0.5 && poly.parameter_value(1) == 0.5);
    engine.reset();
    ingress.reset();
    GRAFITE_CHECK(poly.parameter_value(0) == 1 && poly.parameter_value(1) == 1);
    note(0, 0x90, 60, 127);
    adapter.process({}, outputs, 1);
    GRAFITE_CHECK(dest(0, 0) == 0.5F);
    return result;
}

void test_exact()
{
    const std::vector<Sample> expected{
        0, 0.25F, 0.5F, 1, 0.875F, 0.375F,
        0.25F, 0.25F, 0.25F, 0, 0.125F, 0.125F
    };
    GRAFITE_CHECK(render(16) == expected);
    GRAFITE_CHECK(render(5) == expected);
    GRAFITE_CHECK(render(1) == expected);
}

void test_schema()
{
    const auto rejects = [](auto&& f) {
        bool rejected = false;
        try { f(); } catch (const std::invalid_argument&) { rejected = true; }
        GRAFITE_CHECK(rejected);
    };
    rejects([] {
        auto b = buses();
        b[0].routes[0].parameter.id = master;
        PolyphonicVoiceNode node(make_voice, 1, 1, 0, 1, 2, b);
    });
    rejects([] {
        auto b = buses();
        b[0].routes[0].parameter.default_value = 2;
        PolyphonicVoiceNode node(make_voice, 1, 1, 0, 1, 2, b);
        node.prepare({1000, 16, 4});
    });
    rejects([] {
        auto b = buses();
        // Bounds/default match the continuous child, but semantics differ.
        b[0].routes[0].parameter.choices =
            {{0, "off"}, {1, "unity"}, {4, "high"}};
        PolyphonicVoiceNode node(make_voice, 1, 1, 0, 1, 2, b);
        node.prepare({1000, 16, 4});
    });
    rejects([] {
        PolyphonicVoiceNode node(make_voice, 1, 1, 0, 1, 2, buses());
        node.prepare({1000, 16, 0});
    });
}

void test_example()
{
    Graph graph;
    auto midi = graph.add_event_input("MIDI");
    auto control = graph.add_event_input("Control");
    auto out = graph.add_audio_output("Stereo", 2);
    auto& node = examples::connect_polyphonic_voice(graph, midi, out, 8, 0,
        0.1, {}, Waveform::saw, SvfSpec{}, examples::Modulation::all, 2,
        control);
    const auto schema = node.parameter_descriptors(PolyphonicVoiceNode::parameter_input);
    GRAFITE_CHECK(schema.size() == 13);
    Engine engine(std::move(graph).compile({48000, 64, 16}));
    GRAFITE_CHECK(engine.graph().parameters().size() == 13);
    auto events = engine.event_input_buffer(control);
    const auto put = [&](ParameterId id, double value) {
        if (!events.push(ParameterEvent::make(0, id, value))) {
            throw std::runtime_error("parameter push");
        }
    };
    put(examples::filter_cutoff_id, 600);
    put(examples::filter_q_id, 2);
    put(examples::vibrato_rate_id, 3);
    put(examples::tremolo_rate_id, 5);
    put(examples::wah_rate_id, 1);
    put(examples::attack_id, 0.02);
    put(examples::decay_id, 0.2);
    put(examples::sustain_id, 0.8);
    put(examples::release_id, 0.3);
    put(examples::vibrato_depth_id, 0.03);
    put(examples::tremolo_depth_id, 0.2);
    put(examples::wah_depth_id, 500);
    auto notes = engine.event_input_buffer(midi);
    const bool ok = notes.push(MidiEvent::make(0, 0x90, 60, 127));
    GRAFITE_CHECK(ok); (void)ok;
    engine.process(64);
    GRAFITE_CHECK(node.parameter_value(1) == 600 && node.parameter_value(2) == 2);
    GRAFITE_CHECK(node.parameter_value(3) == 3 && node.parameter_value(4) == 5 &&
           node.parameter_value(5) == 1);
    GRAFITE_CHECK(node.parameter_value(6) == 0.02 && node.parameter_value(7) == 0.2);
    GRAFITE_CHECK(node.parameter_value(8) == 0.8 && node.parameter_value(9) == 0.3);
    GRAFITE_CHECK(node.parameter_value(10) == 0.03 && node.parameter_value(11) == 0.2);
    GRAFITE_CHECK(node.parameter_value(12) == 500);
    const auto audio = engine.audio_output_buffer(out);
    for (FrameCount i = 0; i < 64; ++i) GRAFITE_CHECK(std::isfinite(audio(0, i)));
}

}  // namespace

int main()
{
    test_exact();
    test_schema();
    test_example();
}
