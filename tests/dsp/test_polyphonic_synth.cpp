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
#include <vector>

#include "grafite/core/engine.hpp"
#include "polyphonic_synth_voice.hpp"

using namespace grafite;
using namespace grafite::dsp;
using event::MidiEvent;

namespace {

using examples::Modulation;

std::vector<Sample> render(std::size_t capacity, FrameCount block,
    Waveform waveform, Modulation modulation,
    std::optional<SvfSpec> filter, unsigned notes)
{
    Graph graph;
    const auto midi = graph.add_event_input("MIDI");
    const auto output = graph.add_audio_output("Stereo", 2);
    auto& poly = examples::connect_polyphonic_voice(graph, midi, output,
        capacity, 0, 0.1, {0.002, 0.003, 0.7, 0.005}, waveform, filter,
        modulation, 12);
    Engine engine(std::move(graph).compile({8000, 64, 64}));
    const auto out = engine.audio_output_buffer(output);
    std::vector<event::Event> score;
    for (unsigned n = 0; n < notes; ++n) {
        score.push_back(MidiEvent::make(n * 2, 0x90, 60 + n, 127));
    }
    score.push_back(MidiEvent::make(64, 0xb0, 1, 127));
    score.push_back(MidiEvent::make(123, 0xe0, 127, 127));
    score.push_back(MidiEvent::make(180, 0xb0, 64, 127));
    for (unsigned n = 0; n < notes; ++n) {
        score.push_back(MidiEvent::make(200 + n, 0x80, 60 + n, 0));
    }
    score.push_back(MidiEvent::make(260, 0xb0, 121, 0));
    std::vector<Sample> samples;
    for (FrameIndex pos = 0; pos < 384;) {
        const auto frames = std::min<FrameCount>(block, 384 - pos);
        engine.clear_event_inputs();
        auto events = engine.event_input_buffer(midi);
        for (const auto& e : score) {
            if (e.frame_offset() >= pos && e.frame_offset() < pos + frames) {
                const bool ok = events.push(e.with_frame_offset(
                    e.frame_offset() - pos));
                GRAFITE_CHECK(ok); (void)ok;
            }
        }
        engine.process(frames);
        for (FrameCount i = 0; i < frames; ++i) {
            GRAFITE_CHECK(std::isfinite(out(0, i)) && out(0, i) == out(1, i));
            samples.push_back(out(0, i));
        }
        pos += frames;
    }
    for (std::size_t i = 0; i < capacity; ++i) {
        GRAFITE_CHECK(poly.allocator().voice(i).phase == VoicePhase::idle);
    }
    double energy = 0;
    for (auto sample : samples) energy += sample * sample;
    GRAFITE_CHECK(energy > 1e-6);
    for (std::size_t i = 300; i < samples.size(); ++i) {
        GRAFITE_CHECK(samples[i] == 0);
    }
    return samples;
}

void test_configurations()
{
    const auto filter = SvfSpec{FilterMode::lowpass, 1000, 0.707};
    for (auto shape : {Waveform::sine, Waveform::triangle,
                       Waveform::saw, Waveform::square}) {
        const auto dry = render(8, 64, shape, Modulation::off, {}, 10);
        GRAFITE_CHECK(dry == render(8, 17, shape, Modulation::off, {}, 10));
    }
    const auto dry = render(16, 64, Waveform::saw, Modulation::off, filter, 18);
    for (auto mode : {Modulation::vibrato, Modulation::tremolo,
                      Modulation::wah, Modulation::all, Modulation::wheel}) {
        const auto a = render(16, 64, Waveform::saw, mode, filter, 18);
        GRAFITE_CHECK(a == render(16, 17, Waveform::saw, mode, filter, 18));
        GRAFITE_CHECK(a != dry);
    }
    for (auto mode : {FilterMode::lowpass, FilterMode::highpass,
                      FilterMode::bandpass, FilterMode::notch}) {
        const auto spec = SvfSpec{mode, 1000, 0.707};
        const auto a = render(8, 64, Waveform::saw, Modulation::off, spec, 8);
        GRAFITE_CHECK(a == render(8, 17, Waveform::saw, Modulation::off, spec, 8));
    }
}

void test_fixed_gain()
{
    const auto a = render(8, 64, Waveform::sine, Modulation::off, {}, 1);
    const auto b = render(16, 64, Waveform::sine, Modulation::off, {}, 1);
    for (std::size_t i = 0; i < a.size(); ++i) {
        GRAFITE_CHECK(std::abs(a[i] - 2 * b[i]) < 1e-7);
    }
}

}  // namespace

int main()
{
    test_configurations();
    test_fixed_gain();
}
