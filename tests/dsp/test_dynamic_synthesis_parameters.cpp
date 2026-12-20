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
#include <limits>
#include <stdexcept>
#include <vector>

#include "grafite/core/engine.hpp"
#include "grafite/dsp/adsr.hpp"
#include "grafite/dsp/modulation_depth.hpp"
#include "grafite/dsp/pitch_scale.hpp"
#include "polyphonic_synth_voice.hpp"

using namespace grafite;
using namespace grafite::dsp;
using event::ParameterEvent;
using event::MidiEvent;

namespace {

void push(event::EventBufferView target, const event::Event& e)
{
    if (!target.push(e)) throw std::runtime_error("Event buffer full");
}

std::vector<Sample> envelope(FrameCount block)
{
    Graph g;
    auto gate = g.add_audio_input("Gate", 1);
    auto kill = g.add_audio_input("Kill", 1);
    auto control = g.add_event_input("Control");
    auto output = g.add_audio_output("Envelope", 1);
    auto complete = g.add_audio_output("Complete", 1);
    auto& node = g.add_node<AdsrNode>(AdsrSpec{0.004, 0.002, 0.5, 0.004});
    g.connect(gate, node, AudioInputIndex{0});
    g.connect(kill, node, AudioInputIndex{1});
    g.connect(control, node, EventInputIndex{0});
    g.connect(node, AudioOutputIndex{0}, output);
    g.connect(node, AudioOutputIndex{1}, complete);
    Engine engine(std::move(g).compile({1000, 32, 16}));
    const auto a = engine.audio_input_buffer(gate);
    const auto k = engine.audio_input_buffer(kill);
    const auto o = engine.audio_output_buffer(output);
    const auto done = engine.audio_output_buffer(complete);
    const std::vector<event::Event> score{
        ParameterEvent::make(1, AdsrNode::attack_id, 0.002),
        ParameterEvent::make(4, AdsrNode::sustain_id, 0.75),
        ParameterEvent::make(5, AdsrNode::sustain_id, 0.25),
        ParameterEvent::make(7, AdsrNode::release_id, 0.002),
        ParameterEvent::make(9, AdsrNode::release_id, 0.004),
        ParameterEvent::make(10, AdsrNode::attack_id, -1),
        ParameterEvent::make(11, AdsrNode::attack_id, 0.001),
        ParameterEvent::make(11, AdsrNode::attack_id, 0.002)
    };
    std::vector<Sample> result;
    for (FrameCount pos = 0; pos < 15;) {
        const auto n = std::min(block, 15 - pos);
        engine.clear_event_inputs();
        for (const auto& e : score) {
            if (e.frame_offset() >= pos && e.frame_offset() < pos + n) {
                push(engine.event_input_buffer(control),
                     e.with_frame_offset(e.frame_offset() - pos));
            }
        }
        for (FrameCount i = 0; i < n; ++i) {
            const auto time = pos + i;
            a(0, i) = time < 8 || time >= 10 ? 1 : 0;
            k(0, i) = time == 12 ? 1 : 0;
        }
        engine.process(n);
        for (FrameCount i = 0; i < n; ++i) {
            result.push_back(o(0, i));
            GRAFITE_CHECK(done(0, i) == (pos + i == 9 ? 1 : 0));
        }
        pos += n;
    }
    engine.clear_event_inputs();
    engine.reset();
    a(0, 0) = 1;
    k(0, 0) = 0;
    engine.process(1);
    GRAFITE_CHECK(o(0, 0) == 0.25F);
    return result;
}

void test_envelope()
{
    const std::vector<Sample> expected{
        0.25F, 0.5F, 0.75F, 1, 0.875F, 0.75F, 0.25F, 0.25F,
        0.125F, 0, 0.5F, 1, 0.5F, 1, 0.625F
    };
    GRAFITE_CHECK(envelope(32) == expected);
    GRAFITE_CHECK(envelope(5) == expected);
    GRAFITE_CHECK(envelope(1) == expected);
}

std::vector<Sample> retrigger_envelope(FrameCount block)
{
    Graph g;
    const auto gate = g.add_audio_input("Gate", 1);
    const auto kill = g.add_audio_input("Kill", 1);
    const auto trigger = g.add_audio_input("Retrigger", 1);
    const auto out = g.add_audio_output("Envelope", 1);
    const auto complete = g.add_audio_output("Complete", 1);
    auto& node = g.add_node<AdsrNode>(AdsrSpec{0.004, 0.002, 0.5, 0.004}, true);
    g.connect(gate, node, AudioInputIndex{0});
    g.connect(kill, node, AudioInputIndex{1});
    g.connect(trigger, node, AudioInputIndex{2});
    g.connect(node, AudioOutputIndex{0}, out);
    g.connect(node, AudioOutputIndex{1}, complete);
    Engine engine(std::move(g).compile({1000, 32, 16}));
    auto a = engine.audio_input_buffer(gate);
    auto b = engine.audio_input_buffer(kill);
    auto c = engine.audio_input_buffer(trigger);
    const auto x = engine.audio_output_buffer(out);
    const auto done = engine.audio_output_buffer(complete);
    std::vector<Sample> result;
    for (FrameCount pos = 0; pos < 16;) {
        const auto n = std::min(block, 16 - pos);
        for (FrameCount i = 0; i < n; ++i) {
            const auto t = pos + i;
            a(0, i) = t != 11 && t != 13;
            b(0, i) = t == 12 || t == 13;
            c(0, i) = t == 15 ? std::numeric_limits<Sample>::quiet_NaN() :
                static_cast<Sample>(t == 2 || t == 8 || t == 9 ||
                                    t == 11 || t == 12 || t == 13);
        }
        engine.process(n);
        for (FrameCount i = 0; i < n; ++i) {
            result.push_back(x(0, i));
            GRAFITE_CHECK(done(0, i) == (pos + i == 13));
        }
        pos += n;
    }
    return result;
}

void test_retrigger_envelope()
{
    const std::vector<Sample> expected{0.25F, 0.5F, 0.625F, 0.75F, 0.875F, 1,
        0.75F, 0.5F, 0.625F, 0.71875F, 0.8125F, 0.609375F, 0.25F, 0, 0.25F, 0.5F};
    GRAFITE_CHECK(retrigger_envelope(32) == expected);
    GRAFITE_CHECK(retrigger_envelope(1) == expected);
    GRAFITE_CHECK(retrigger_envelope(7) == expected);
    AdsrState immediate({0, 0, 0.25, 0});
    immediate.prepare({1000, 32, 16});
    GRAFITE_CHECK(immediate.next(1) == 0.25F);
    GRAFITE_CHECK(immediate.next(1, true) == 0.25F);
    GRAFITE_CHECK(immediate.next(0, true) == 0 && immediate.idle());
}

void test_depth()
{
    for (auto shape : {ModulationShape::ratio, ModulationShape::attenuation,
                      ModulationShape::bipolar}) {
        Graph g;
        auto input = g.add_audio_input("LFO", 1);
        auto output = g.add_audio_output("Depth", 1);
        auto control = g.add_event_input("Control");
        auto& node = g.add_node<ModulationDepthNode>(shape, 0.25, 0.5);
        g.connect(input, node, AudioInputIndex{0});
        g.connect(node, AudioOutputIndex{0}, output);
        g.connect(control, node, EventInputIndex{0});
        Engine engine(std::move(g).compile({1000, 8, 8}));
        const auto a = engine.audio_input_buffer(input);
        const auto o = engine.audio_output_buffer(output);
        for (FrameCount i = 0; i < 5; ++i) a(0, i) = -1;
        push(engine.event_input_buffer(control),
             ParameterEvent::make(1, ModulationDepthNode::depth_id, 0.5));
        push(engine.event_input_buffer(control),
             ParameterEvent::make(2, ModulationDepthNode::depth_id, 1));
        push(engine.event_input_buffer(control),
             ParameterEvent::make(3, ModulationDepthNode::depth_id, 0));
        engine.process(5);
        const auto expected = [&](double d) {
            return shape == ModulationShape::ratio ? 1-d :
                shape == ModulationShape::attenuation ? 1-2*d : -d;
        };
        GRAFITE_CHECK(o(0, 0) == expected(0.25) && o(0, 1) == expected(0.5));
        GRAFITE_CHECK(o(0, 2) == expected(0.5) && o(0, 3) == expected(0));
        GRAFITE_CHECK(o(0, 4) == expected(0));
        engine.clear_event_inputs();
        engine.reset();
        engine.process(1);
        GRAFITE_CHECK(o(0, 0) == expected(0.25));
    }
}

std::vector<Sample> pitch_scale(FrameCount block)
{
    Graph g;
    const auto in = g.add_audio_input("Hz", 1);
    const auto out = g.add_audio_output("Hz", 1);
    const auto control = g.add_event_input("Pitch");
    auto& node = g.add_node<PitchScaleNode>(3, 0, 0.004);
    g.connect(in, node, AudioInputIndex{0});
    g.connect(control, node, EventInputIndex{0});
    g.connect(node, AudioOutputIndex{0}, out);
    Engine engine(std::move(g).compile({1000, 32, 16}));
    const auto a = engine.audio_input_buffer(in);
    const auto b = engine.audio_output_buffer(out);
    const std::vector<event::Event> score{
        ParameterEvent::make(1, PitchScaleNode::range_id, 4),
        ParameterEvent::make(2, PitchScaleNode::range_id, 4),
        ParameterEvent::make(3, PitchScaleNode::range_id, 4.5),
        ParameterEvent::make(5, PitchScaleNode::range_id, 2),
        ParameterEvent::make(5, PitchScaleNode::range_id, 3),
        ParameterEvent::make(6, PitchScaleNode::cents_id, 101),
        ParameterEvent::make_initial(9, PitchScaleNode::cents_id, 100),
        ParameterEvent::make_initial(9, PitchScaleNode::range_id, 1)
    };
    std::vector<Sample> result;
    for (FrameCount pos = 0; pos < 14;) {
        const auto n = std::min(block, 14 - pos);
        engine.clear_event_inputs();
        for (const auto& e : score)
            if (e.frame_offset() >= pos && e.frame_offset() < pos + n)
                push(engine.event_input_buffer(control),
                     e.with_frame_offset(e.frame_offset() - pos));
        for (FrameCount i = 0; i < n; ++i)
            a(0, i) = pos + i == 10 ? -1 : pos + i == 11 ?
                std::numeric_limits<Sample>::quiet_NaN() : 440;
        engine.process(n);
        for (FrameCount i = 0; i < n; ++i) result.push_back(b(0, i));
        pos += n;
    }
    engine.clear_event_inputs();
    engine.reset();
    a(0, 0) = 440;
    engine.process(1);
    GRAFITE_CHECK(b(0, 0) == 440);
    return result;
}

void test_pitch_scale()
{
    const auto a = pitch_scale(32);
    GRAFITE_CHECK(a == pitch_scale(1) && a == pitch_scale(5));
    const std::vector<Sample> expected{440, 550, 660, 770, 880,
                                       770, 660, 550, 440};
    GRAFITE_CHECK(std::equal(expected.begin(), expected.end(), a.begin()));
    GRAFITE_CHECK_NEAR(a[9], 110 * std::exp2(1.0 / 12), 1e-5);
    GRAFITE_CHECK(a[10] == 0 && a[11] == 0 && a[12] == a[9]);
}

// Real example graph, updates while idle, held, releasing and stolen.
std::vector<Sample> synth(FrameCount block, bool change,
                          VoiceOverlapSpec overlap = {})
{
    Graph g;
    auto midi = g.add_event_input("MIDI");
    auto control = g.add_event_input("Patch");
    auto output = g.add_audio_output("Stereo", 2);
    auto& poly = examples::connect_polyphonic_voice(g, midi, output, 2, 0,
        0.1, {0.002, 0.003, 0.7, 0.005}, Waveform::saw, SvfSpec{},
        examples::Modulation::all, 2, control, 0.005, VoiceMix::capacity,
        overlap.reserve_voices ? 0.003 : 0, overlap);
    Engine engine(std::move(g).compile({8000, 64, 16}));
    const std::vector<event::Event> notes{
        MidiEvent::make(10, 0x90, 60, 127),
        MidiEvent::make(20, 0x90, 64, 127),
        MidiEvent::make(60, 0x80, 60, 0),
        MidiEvent::make(75, 0x90, 67, 127),
        MidiEvent::make(120, 0x80, 64, 0),
        MidiEvent::make(130, 0x80, 67, 0)
    };
    const std::vector<event::Event> patch{
        ParameterEvent::make(0, examples::attack_id, 0.004),
        ParameterEvent::make(25, examples::vibrato_depth_id, 0.1),
        ParameterEvent::make(40, examples::sustain_id, 0.3),
        ParameterEvent::make(65, examples::tremolo_depth_id, 0.1),
        ParameterEvent::make(75, examples::wah_depth_id, 100),
        ParameterEvent::make(100, examples::release_id, 0.002)
    };
    std::vector<Sample> samples;
    const auto out = engine.audio_output_buffer(output);
    for (FrameCount pos = 0; pos < 192;) {
        const auto n = std::min(block, 192-pos);
        engine.clear_event_inputs();
        const auto fill = [&](GraphEventInputId id, const auto& score) {
            for (const auto& e : score) {
                if (e.frame_offset() >= pos && e.frame_offset() < pos+n) {
                    push(engine.event_input_buffer(id),
                         e.with_frame_offset(e.frame_offset()-pos));
                }
            }
        };
        fill(midi, notes);
        if (change) fill(control, patch);
        engine.process(n);
        for (FrameCount i = 0; i < n; ++i) {
            GRAFITE_CHECK(std::isfinite(out(0,i)) && out(0,i) == out(1,i));
            samples.push_back(out(0,i));
        }
        pos += n;
    }
    GRAFITE_CHECK(poly.allocator().voice(0).phase == VoicePhase::idle);
    GRAFITE_CHECK(poly.allocator().voice(1).phase == VoicePhase::idle);
    GRAFITE_CHECK(poly.allocator().stats().steals == 1);
    GRAFITE_CHECK(samples.back() == 0);
    if (poly.pending_transitions()) throw std::runtime_error("Pending voice tails");
    if (overlap.reserve_voices && poly.overlap_transitions() != 1)
        throw std::runtime_error("Expected a waveform overlap");
    return samples;
}

}  // namespace

int main()
{
    test_envelope();
    test_retrigger_envelope();
    test_depth();
    test_pitch_scale();
    const auto a = synth(64, true);
    GRAFITE_CHECK(a == synth(17, true));
    GRAFITE_CHECK(a == synth(1, true));
    GRAFITE_CHECK(a != synth(64, false));
    const auto b = synth(64, true, {1, 0.005});
    if (b != synth(17, true, {1, 0.005}) || b != synth(1, true, {1, 0.005}))
        throw std::runtime_error("Overlap patch partition regression");
}
