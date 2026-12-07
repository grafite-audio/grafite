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
#include <vector>

#include "grafite/core/engine.hpp"
#include "grafite/core/graph.hpp"
#include "grafite/dsp/envelope.hpp"
#include "monophonic_voice.hpp"

using namespace grafite;
using namespace grafite::dsp;
using namespace grafite::event;

namespace {

bool near(double a, double b) { return std::abs(a - b) < 1e-6; }

void test_envelope_equivalence()
{
    const AdsrSpec spec{0.003, 0.002, 0.5, 0.004};
    EnvelopeNode legacy(2, spec);
    AdsrNode adsr(spec);
    ControlMathNode multiply(ControlOperation::multiply);
    VcaNode vca(2);
    const ProcessSpec ps{1000, 16, 8};
    for (Node* n : std::array<Node*, 4>{&legacy, &adsr, &multiply, &vca}) {
        n->prepare(ps);
    }
    AudioBuffer in(2, 16), gate(1, 16), velocity(1, 16);
    AudioBuffer env(1, 16), gain(1, 16), a(2, 16), b(2, 16);
    const std::array<ConstAudioBufferView, 3> old_inputs{
        in.view(), gate.view(), velocity.view()};
    const std::array<ConstAudioBufferView, 1> adsr_inputs{gate.view()};
    const std::array<ConstAudioBufferView, 2> math_inputs{
        env.view(), velocity.view()};
    const std::array<ConstAudioBufferView, 2> vca_inputs{in.view(), gain.view()};
    std::array<AudioBufferView, 1> old_out{a.view()}, adsr_out{env.view()},
        math_out{gain.view()}, vca_out{b.view()};
    const auto run = [&](FrameCount frames, FrameIndex start) {
        for (FrameCount i = 0; i < frames; ++i) {
            const auto t = start + i;
            in.view()(0, i) = 1;
            in.view()(1, i) = -0.5F;
            gate.view()(0, i) = (t >= 1 && t < 7) ||
                (t >= 9 && t < 13) ? 1 : 0;
            velocity.view()(0, i) = t < 9 ? 0.75F : 0.5F;
        }
        legacy.process({frames, start, old_inputs, old_out, {}, {}});
        adsr.process({frames, start, adsr_inputs, adsr_out, {}, {}});
        multiply.process({frames, start, math_inputs, math_out, {}, {}});
        vca.process({frames, start, vca_inputs, vca_out, {}, {}});
        for (FrameCount i = 0; i < frames; ++i) {
            GRAFITE_CHECK(a.view()(0, i) == b.view()(0, i));
            GRAFITE_CHECK(a.view()(1, i) == b.view()(1, i));
            GRAFITE_CHECK(env.view()(0, i) >= 0 && env.view()(0, i) <= 1);
        }
    };
    run(8, 0);
    run(12, 8);
    GRAFITE_CHECK(b.view()(0, 11) == 0);
    legacy.reset();
    adsr.reset();
    run(16, 0);
}

void test_math_vca()
{
    ControlMathNode affine(ControlOperation::add, 2, 1);
    VcaNode vca(1);
    AudioBuffer x(1, 5), y(1, 5), z(1, 5), signal(1, 5), out(1, 5);
    const std::array<Sample, 5> a{0, 1, -1,
        std::numeric_limits<Sample>::infinity(), 3};
    for (FrameCount i = 0; i < 5; ++i) {
        x.view()(0, i) = a[i];
        y.view()(0, i) = 0;
        signal.view()(0, i) = 2;
    }
    const std::array<ConstAudioBufferView, 2> inputs{x.view(), y.view()};
    std::array<AudioBufferView, 1> outputs{z.view()};
    affine.process({5, 0, inputs, outputs, {}, {}});
    GRAFITE_CHECK(z.view()(0, 0) == 1 && z.view()(0, 1) == 3);
    GRAFITE_CHECK(z.view()(0, 2) == -1 && z.view()(0, 3) == 0);
    GRAFITE_CHECK(z.view()(0, 4) == 7);
    const std::array<ConstAudioBufferView, 2> vi{signal.view(), z.view()};
    std::array<AudioBufferView, 1> vo{out.view()};
    vca.process({5, 0, vi, vo, {}, {}});
    GRAFITE_CHECK(out.view()(0, 0) == 2 && out.view()(0, 1) == 6);
    for (FrameCount i = 2; i < 5; ++i) GRAFITE_CHECK(out.view()(0, i) == 0);
}

void test_lfo()
{
    Graph g;
    auto control = g.add_event_input("Rate");
    auto output = g.add_audio_output("LFO", 1);
    auto& lfo = g.add_node<LfoNode>(25);
    g.connect(control, lfo, EventInputIndex{0});
    g.connect(lfo, AudioOutputIndex{0}, output);
    for (const auto& d : lfo.parameter_descriptors(EventInputIndex{0})) {
        g.expose_parameter(control, d);
    }
    Engine engine(std::move(g).compile({100, 8, 8}));
    auto events = engine.event_input_buffer(control);
    const bool ok = events.push(ParameterEvent::make(2, LfoNode::rate_id, 0));
    GRAFITE_CHECK(ok); (void)ok;
    engine.process(4);
    auto out = engine.audio_output_buffer(output);
    GRAFITE_CHECK(near(out(0, 0), 0) && near(out(0, 1), 1));
    GRAFITE_CHECK(near(out(0, 2), 0) && near(out(0, 3), 0));
    engine.clear_event_inputs();
    events = engine.event_input_buffer(control);
    const bool resumed = events.push(ParameterEvent::make(1, LfoNode::rate_id, 25));
    GRAFITE_CHECK(resumed); (void)resumed;
    engine.process(4);
    GRAFITE_CHECK(near(out(0, 0), 0) && near(out(0, 1), 0));
    GRAFITE_CHECK(near(out(0, 2), -1) && near(out(0, 3), 0));
    engine.reset();
    engine.process(2);
    GRAFITE_CHECK(near(out(0, 0), 0) && near(out(0, 1), 1));
}

std::vector<Sample> render(examples::Modulation mode, FrameCount block)
{
    Graph g;
    const auto midi = g.add_event_input("MIDI");
    const auto output = g.add_audio_output("Stereo", 2);
    examples::connect_monophonic_voice(g, midi, output, 0, 0.03,
        {0.003, 0.002, 0.7, 0.004}, Waveform::saw,
        SvfSpec{FilterMode::lowpass, 1500, 1}, mode);
    Engine engine(std::move(g).compile({8000, 64, 8}));
    auto out = engine.audio_output_buffer(output);
    std::vector<Sample> result;
    for (FrameIndex pos = 0; pos < 4096;) {
        const FrameCount n = std::min<FrameCount>(block, 4096 - pos);
        engine.clear_event_inputs();
        auto events = engine.event_input_buffer(midi);
        if (pos == 0) {
            const bool ok = events.push(MidiEvent::make(0, 0x90, 69, 100));
            GRAFITE_CHECK(ok); (void)ok;
        }
        if (pos <= 3500 && pos + n > 3500) {
            const bool ok = events.push(MidiEvent::make(
                static_cast<FrameCount>(3500 - pos), 0x80, 69, 0));
            GRAFITE_CHECK(ok); (void)ok;
        }
        engine.process(n);
        for (FrameCount i = 0; i < n; ++i) {
            GRAFITE_CHECK(std::isfinite(out(0, i)) && out(0, i) == out(1, i));
            result.push_back(out(0, i));
        }
        pos += n;
    }
    GRAFITE_CHECK(result.back() == 0);
    return result;
}

void test_voice_modulation()
{
    using examples::Modulation;
    const auto dry = render(Modulation::off, 64);
    GRAFITE_CHECK(dry == render(Modulation::off, 17));
    for (auto mode : {Modulation::vibrato, Modulation::tremolo,
                      Modulation::wah, Modulation::all}) {
        const auto a = render(mode, 64);
        GRAFITE_CHECK(a == render(mode, 17));
        double difference = 0, energy = 0;
        for (std::size_t i = 0; i < a.size(); ++i) {
            difference += std::abs(a[i] - dry[i]);
            energy += std::abs(a[i]);
        }
        GRAFITE_CHECK(difference > 0.01 && energy > 0.01);
    }
}

}  // namespace

int main()
{
    test_envelope_equivalence();
    test_math_vca();
    test_lfo();
    test_voice_modulation();
}
