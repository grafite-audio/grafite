// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <array>
#include <utility>
#include <vector>

#include "check.hpp"
#include "grafite/core/engine.hpp"
#include "grafite/core/graph.hpp"
#include "grafite/dsp/gain.hpp"
#include "grafite/dsp/adsr.hpp"
#include "grafite/dsp/dynamic_oscillator.hpp"
#include "grafite/dsp/noise.hpp"
#include "grafite/dsp/signal_enable.hpp"
#include "grafite/dsp/pitch_scale.hpp"
#include "grafite/dsp/frequency_source.hpp"
#include "grafite/dsp/frequency_tracking.hpp"
#include "grafite/dsp/state_variable_filter.hpp"
#include "grafite/dsp/linear_ladder.hpp"
#include "grafite/dsp/nonlinear_ladder.hpp"
#include "grafite/dsp/oversampled_ladder.hpp"
#include "grafite/dsp/crossfade.hpp"
#include "grafite/dsp/pitch_modulation.hpp"
#include "grafite/dsp/midi_note_controller.hpp"
#include "grafite/event/parameter_event.hpp"

namespace grafite::test {

struct GainFixture {
    Graph graph;
    GraphAudioInputId input = graph.add_audio_input("In", 1);
    GraphAudioOutputId output = graph.add_audio_output("Out", 1);
    GraphEventInputId control = graph.add_event_input("Gain");

    explicit GainFixture(double gain)
    {
        auto& node = graph.add_node<dsp::GainNode>(1, gain);
        graph.connect(input, node, AudioInputIndex{0});
        graph.connect(node, AudioOutputIndex{0}, output);
        graph.connect(control, node, EventInputIndex{0});
    }
};

inline constexpr ProcessSpec probe_spec{48000, 64, 16};

// run() wraps only the measured call; construction and test diagnostics
// remain outside it. Each block executes real graph work.
template<class Run>
void exercise_processing(Run&& run)
{
    GainFixture fixture(0.5);
    Engine engine(std::move(fixture.graph).compile(probe_spec));
    auto input = engine.audio_input_buffer(fixture.input);
    auto output = engine.audio_output_buffer(fixture.output);

    for (FrameCount frames : {64, 1, 17, 0, 32, 63}) {
        engine.clear_event_inputs();
        auto events = engine.event_input_buffer(fixture.control);
        if (frames) {
            GRAFITE_CHECK(events.push(event::ParameterEvent::make(
                frames / 2, dsp::GainNode::gain_id, 0.25)));
        }
        run([&] {
            engine.clear_audio_inputs(frames);
            for (FrameCount i = 0; i < frames; ++i) input(0, i) = 1;
            engine.process(frames);
        });
        if (frames) {
            GRAFITE_CHECK(output(0, frames - 1) == 0.25F);
        }
    }
    GRAFITE_CHECK(engine.frame_position() == 177);

    // Prepared oscillator, including rapid retargets during a crossfade.
    Graph oscillator;
    const auto frequency = oscillator.add_audio_input("Hz", 1);
    const auto wave_control = oscillator.add_event_input("Waveform");
    const auto pitch_control = oscillator.add_event_input("Pitch");
    const auto source_control = oscillator.add_event_input("Frequency source");
    const auto blend_control = oscillator.add_event_input("Mix");
    const auto cv = oscillator.add_audio_input("Semitone CV", 1);
    const auto wave_out = oscillator.add_audio_output("Audio", 1);
    auto& node = oscillator.add_node<dsp::DynamicOscillatorNode>();
    auto& pitch = oscillator.add_node<dsp::PitchScaleNode>();
    auto& frequency_source = oscillator.add_node<dsp::FrequencySourceNode>();
    oscillator.connect(frequency, frequency_source, AudioInputIndex{0});
    oscillator.connect(source_control, frequency_source, EventInputIndex{0});
    oscillator.connect(frequency_source, AudioOutputIndex{0}, pitch, AudioInputIndex{0});
    oscillator.connect(pitch_control, pitch, EventInputIndex{0});
    auto& blend = oscillator.add_node<dsp::CrossfadeNode>();
    auto& mod = oscillator.add_node<dsp::PitchModulationNode>();
    oscillator.connect(cv, blend, AudioInputIndex{0});
    oscillator.connect(blend_control, blend, EventInputIndex{0});
    oscillator.connect(pitch, AudioOutputIndex{0}, mod, AudioInputIndex{0});
    oscillator.connect(blend, AudioOutputIndex{0}, mod, AudioInputIndex{1});
    oscillator.connect(mod, AudioOutputIndex{0}, node, AudioInputIndex{0});
    oscillator.connect(wave_control, node, EventInputIndex{0});
    oscillator.connect(node, AudioOutputIndex{0}, wave_out);
    Engine wave_engine(std::move(oscillator).compile(probe_spec));
    auto hz = wave_engine.audio_input_buffer(frequency);
    auto semitones = wave_engine.audio_input_buffer(cv);
    auto wave = wave_engine.audio_output_buffer(wave_out);
    unsigned choice = 0;
    for (FrameCount frames : {64, 1, 17, 0, 32, 63, 64}) {
        wave_engine.clear_event_inputs();
        if (frames)
            GRAFITE_CHECK(wave_engine.event_input_buffer(wave_control).push(
                event::ParameterEvent::make(0, dsp::DynamicOscillatorNode::waveform_id,
                                            ++choice % 8)));
        if (frames)
            GRAFITE_CHECK(wave_engine.event_input_buffer(pitch_control).push(
                event::ParameterEvent::make(0, dsp::PitchScaleNode::range_id,
                                            choice % 6)));
        if (frames) {
            auto events = wave_engine.event_input_buffer(source_control);
            GRAFITE_CHECK(events.push(event::ParameterEvent::make(
                0, dsp::FrequencySourceNode::mode_id, choice % 2)));
            GRAFITE_CHECK(events.push(event::ParameterEvent::make(
                0, dsp::FrequencySourceNode::range_id, (choice / 2) % 2)));
            GRAFITE_CHECK(events.push(event::ParameterEvent::make(
                frames / 2, dsp::FrequencySourceNode::frequency_id, 320 + choice)));
        }
        if (frames)
            GRAFITE_CHECK(wave_engine.event_input_buffer(blend_control).push(
                event::ParameterEvent::make(0, dsp::CrossfadeNode::mix_id,
                                            0.25 * (choice % 5))));
        run([&] {
            wave_engine.clear_audio_inputs(frames);
            for (FrameCount i = 0; i < frames; ++i) {
                hz(0, i) = 440;
                semitones(0, i) = i % 2 ? 12 : -12;
            }
            wave_engine.process(frames);
        });
        for (FrameCount i = 0; i < frames; ++i)
            GRAFITE_CHECK(std::isfinite(wave(0, i)) && std::abs(wave(0, i)) <= 1.000001);
    }

    run([&] { frequency_source.reset(); blend.reset(); mod.reset(); });
    GRAFITE_CHECK(frequency_source.parameter_target(EventInputIndex{0},
                  dsp::FrequencySourceNode::mode_id) == 0);

    Graph filter_graph;
    const auto filter_signal = filter_graph.add_audio_input("Input", 1);
    const auto pitch_hz = filter_graph.add_audio_input("Pitch Hz", 1);
    const auto tracking_control = filter_graph.add_event_input("Tracking");
    const auto filter_out = filter_graph.add_audio_output("Filtered", 1);
    auto& track = filter_graph.add_node<dsp::FrequencyTrackingNode>(440, 0.5);
    auto& filter = filter_graph.add_node<dsp::StateVariableFilterNode>(
        1, dsp::SvfSpec{}, 0.02, true);
    filter_graph.connect(filter_signal, filter, AudioInputIndex{0});
    filter_graph.connect(pitch_hz, track, AudioInputIndex{0});
    filter_graph.connect(tracking_control, track, EventInputIndex{0});
    filter_graph.connect(track, AudioOutputIndex{0}, filter, AudioInputIndex{3});
    filter_graph.connect(filter, AudioOutputIndex{0}, filter_out);
    Engine filter_engine(std::move(filter_graph).compile(probe_spec));
    auto filter_input = filter_engine.audio_input_buffer(filter_signal);
    auto filter_pitch = filter_engine.audio_input_buffer(pitch_hz);
    auto filtered = filter_engine.audio_output_buffer(filter_out);
    for (FrameCount frames : {64, 1, 17, 0, 32, 63, 64}) {
        filter_engine.clear_event_inputs();
        if (frames)
            GRAFITE_CHECK(filter_engine.event_input_buffer(tracking_control).push(
                event::ParameterEvent::make(0, dsp::FrequencyTrackingNode::depth_id,
                                            frames % 2 ? 1 : 0)));
        run([&] {
            filter_engine.clear_audio_inputs(frames);
            for (FrameCount i = 0; i < frames; ++i) {
                filter_input(0, i) = i % 2 ? 1 : -1;
                filter_pitch(0, i) = 220 + 10 * i;
            }
            filter_engine.process(frames);
        });
        for (FrameCount i = 0; i < frames; ++i)
            GRAFITE_CHECK(std::isfinite(filtered(0, i)));
    }
    run([&] { track.reset(); filter.reset(); });

    // Exercise changing cutoff, feedback, and prepared reset.
    {
        Graph g;
        const auto signal = g.add_audio_input("Ladder signal", 2);
        const auto cutoff = g.add_audio_input("Ladder cutoff Hz", 1);
        const auto resonance = g.add_audio_input("Ladder resonance", 1);
        const auto octave = g.add_audio_input("Ladder octave CV", 1);
        const auto control = g.add_event_input("Ladder parameters");
        const auto out = g.add_audio_output("Ladder output", 2);
        auto& ladder = g.add_node<dsp::LinearLadderNode>(
            2, dsp::LinearLadderSpec{1000, 2}, 0.02);
        g.connect(signal, ladder, AudioInputIndex{0});
        g.connect(cutoff, ladder, AudioInputIndex{1});
        g.connect(resonance, ladder, AudioInputIndex{2});
        g.connect(octave, ladder, AudioInputIndex{3});
        g.connect(control, ladder, EventInputIndex{0});
        g.connect(ladder, AudioOutputIndex{0}, out);
        Engine e(std::move(g).compile(probe_spec));
        auto audio = e.audio_input_buffer(signal);
        auto hz_cv = e.audio_input_buffer(cutoff);
        auto k_cv = e.audio_input_buffer(resonance);
        auto oct_cv = e.audio_input_buffer(octave);
        auto y = e.audio_output_buffer(out);
        for (FrameCount frames : {64, 1, 17, 0, 32, 63, 64}) {
            e.clear_event_inputs();
            if (frames)
                GRAFITE_CHECK(e.event_input_buffer(control).push(
                    event::ParameterEvent::make(0, dsp::LinearLadderNode::cutoff_id,
                                                frames % 2 ? 3000 : 1000)));
            run([&] {
                e.clear_audio_inputs(frames);
                for (FrameCount i = 0; i < frames; ++i) {
                    audio(0, i) = i % 2 ? 0.5F : -0.5F;
                    hz_cv(0, i) = 10 * i;
                    k_cv(0, i) = i % 2 ? 0.5F : -0.5F;
                    oct_cv(0, i) = i % 2 ? 0.5F : -0.5F;
                }
                e.process(frames);
            });
            for (FrameCount i = 0; i < frames; ++i)
                GRAFITE_CHECK(std::isfinite(y(0, i)) && y(1, i) == 0);
        }
        run([&] { ladder.reset(); });
        GRAFITE_CHECK(ladder.parameter_target(EventInputIndex{0},
                      dsp::LinearLadderNode::cutoff_id) == 1000);
    }

    // Nonlinear solver and changing drive must remain allocation-free.
    {
        Graph g;
        const auto signal = g.add_audio_input("Nonlinear signal", 2);
        const auto cv = g.add_audio_input("Nonlinear cutoff", 1);
        const auto k_cv = g.add_audio_input("Nonlinear resonance", 1);
        const auto control = g.add_event_input("Nonlinear parameters");
        const auto out = g.add_audio_output("Nonlinear output", 2);
        auto& ladder = g.add_node<dsp::NonlinearLadderNode>(
            2, dsp::NonlinearLadderSpec{15000, 5, 2}, 0.02);
        g.connect(signal, ladder, AudioInputIndex{0});
        g.connect(cv, ladder, AudioInputIndex{1});
        g.connect(k_cv, ladder, AudioInputIndex{2});
        g.connect(control, ladder, EventInputIndex{0});
        g.connect(ladder, AudioOutputIndex{0}, out);
        Engine e(std::move(g).compile(probe_spec));
        auto audio = e.audio_input_buffer(signal);
        auto cutoff = e.audio_input_buffer(cv);
        auto resonance = e.audio_input_buffer(k_cv);
        auto y = e.audio_output_buffer(out);
        for (FrameCount frames : {64, 1, 17, 0, 32, 63, 64}) {
            e.clear_event_inputs();
            if (frames)
                GRAFITE_CHECK(e.event_input_buffer(control).push(
                    event::ParameterEvent::make(0, dsp::NonlinearLadderNode::drive_id,
                                                frames % 2 ? 8 : 0.25)));
            run([&] {
                e.clear_audio_inputs(frames);
                for (FrameCount i = 0; i < frames; ++i) {
                    audio(0, i) = i % 2 ? 4.0F : -4.0F;
                    cutoff(0, i) = i % 2 ? 10000.0F : -10000.0F;
                    resonance(0, i) = i % 2 ? 1.0F : -5.0F;
                }
                e.process(frames);
            });
            for (FrameCount i = 0; i < frames; ++i)
                GRAFITE_CHECK(std::isfinite(y(0, i)) && y(1, i) == 0);
        }
        run([&] { ladder.reset(); });
        GRAFITE_CHECK(ladder.parameter_target(EventInputIndex{0},
                      dsp::NonlinearLadderNode::drive_id) == 2);
    }

    // Both oversampling factors, FIR history, delayed controls and
    // nonlinear solver are exercised inside the prepared probe.
    for (unsigned factor : {2U, 4U}) {
        Graph g;
        const auto signal = g.add_audio_input("Oversampled signal", 2);
        const auto cv = g.add_audio_input("Oversampled cutoff", 1);
        const auto control = g.add_event_input("Oversampled parameters");
        const auto out = g.add_audio_output("Oversampled output", 2);
        auto& ladder = g.add_node<dsp::OversampledLadderNode>(
            2, dsp::NonlinearLadderSpec{15000, 5, 2}, 0.02, factor);
        g.connect(signal, ladder, AudioInputIndex{0});
        g.connect(cv, ladder, AudioInputIndex{1});
        g.connect(control, ladder, EventInputIndex{0});
        g.connect(ladder, AudioOutputIndex{0}, out);
        Engine e(std::move(g).compile(probe_spec));
        auto audio = e.audio_input_buffer(signal);
        auto cutoff = e.audio_input_buffer(cv);
        auto y = e.audio_output_buffer(out);
        for (FrameCount frames : {64, 1, 17, 0, 32, 63, 64}) {
            e.clear_event_inputs();
            if (frames)
                GRAFITE_CHECK(e.event_input_buffer(control).push(
                    event::ParameterEvent::make(0, dsp::OversampledLadderNode::drive_id,
                                                frames % 2 ? 8 : 0.25)));
            run([&] {
                e.clear_audio_inputs(frames);
                for (FrameCount i = 0; i < frames; ++i) {
                    audio(0, i) = i % 2 ? 4.0F : -4.0F;
                    cutoff(0, i) = i % 2 ? 10000.0F : -10000.0F;
                }
                e.process(frames);
            });
            for (FrameCount i = 0; i < frames; ++i)
                GRAFITE_CHECK(std::isfinite(y(0, i)) && y(1, i) == 0);
        }
        run([&] { ladder.reset(); });
        GRAFITE_CHECK(ladder.parameter_target(EventInputIndex{0},
                      dsp::OversampledLadderNode::drive_id) == 2);
    }

    Graph noise;
    const auto noise_control = noise.add_event_input("Color");
    const auto noise_out = noise.add_audio_output("Noise", 1);
    const auto enable_control = noise.add_event_input("Enable");
    auto& source = noise.add_node<dsp::NoiseNode>();
    noise.connect(noise_control, source, EventInputIndex{0});
    auto& enable = noise.add_node<dsp::SignalEnableNode>();
    noise.connect(source, AudioOutputIndex{0}, enable, AudioInputIndex{0});
    noise.connect(enable_control, enable, EventInputIndex{0});
    noise.connect(enable, AudioOutputIndex{0}, noise_out);
    Engine noise_engine(std::move(noise).compile(probe_spec));
    auto noise_samples = noise_engine.audio_output_buffer(noise_out);
    unsigned color = 0;
    for (FrameCount frames : {64, 1, 17, 0, 32, 63, 64}) {
        noise_engine.clear_event_inputs();
        if (frames)
            GRAFITE_CHECK(noise_engine.event_input_buffer(noise_control).push(
                event::ParameterEvent::make(0, dsp::NoiseNode::color_id, ++color % 2)));
        if (frames)
            GRAFITE_CHECK(noise_engine.event_input_buffer(enable_control).push(
                event::ParameterEvent::make(0, dsp::SignalEnableNode::enabled_id, color % 2)));
        run([&] { noise_engine.process(frames); });
        for (FrameCount i = 0; i < frames; ++i)
            GRAFITE_CHECK(std::isfinite(noise_samples(0, i)) &&
                          std::abs(noise_samples(0, i)) <= 1);
    }
    run([&] { source.reset(); enable.reset(); });
    GRAFITE_CHECK(enable.parameter_target(EventInputIndex{0},
                                          dsp::SignalEnableNode::enabled_id) == 1);
    GRAFITE_CHECK(source.parameter_target(EventInputIndex{0}, dsp::NoiseNode::color_id) == 0);

    Graph keys;
    const auto midi = keys.add_event_input("MIDI");
    const auto articulation = keys.add_event_input("Articulation");
    const auto pitch_out = keys.add_audio_output("Pitch", 1);
    auto& notes = keys.add_node<dsp::MidiNoteController>(0, 2, 0,
        dsp::MidiArticulationSpec{0.02, 0, 0, 2});
    const auto release_control = keys.add_event_input("Release mode");
    auto& policy = keys.add_node<dsp::ReleaseModeNode>();
    auto& env = keys.add_node<dsp::AdsrNode>(dsp::AdsrSpec{}, true, true);
    keys.connect(release_control, policy, EventInputIndex{0});
    keys.connect(policy, AudioOutputIndex{0}, env, AudioInputIndex{3});
    const auto env_out = keys.add_audio_output("Envelope", 1);
    keys.connect(notes, AudioOutputIndex{1}, env, AudioInputIndex{0});
    keys.connect(notes, AudioOutputIndex{6}, env, AudioInputIndex{1});
    keys.connect(notes, AudioOutputIndex{7}, env, AudioInputIndex{2});
    keys.connect(env, AudioOutputIndex{0}, env_out);
    keys.connect(midi, notes, EventInputIndex{0});
    keys.connect(articulation, notes, EventInputIndex{1});
    keys.connect(notes, AudioOutputIndex{0}, pitch_out);
    Engine keys_engine(std::move(keys).compile(probe_spec));
    for (unsigned i = 0; i < 8; ++i) {
        keys_engine.clear_event_inputs();
        GRAFITE_CHECK(keys_engine.event_input_buffer(midi).push(
            event::MidiEvent::make(0, 0x90, 60 + i, 100)));
        GRAFITE_CHECK(keys_engine.event_input_buffer(articulation).push(
            event::ParameterEvent::make(0, dsp::MidiNoteController::priority_id, i % 3)));
        GRAFITE_CHECK(keys_engine.event_input_buffer(release_control).push(
            event::ParameterEvent::make(0, dsp::ReleaseModeNode::mode_id, i % 3)));
        run([&] { keys_engine.process(64); });
    }

    run([&] { policy.reset(); env.reset(); });
    GRAFITE_CHECK(policy.parameter_target(EventInputIndex{0},
        dsp::ReleaseModeNode::mode_id) == 0);

    // Independent source graphs fan in to one destination, exercising
    // the same-block routing plan and deterministic reduction.
    GainFixture a(0.5), b(0.25), c(2);
    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(b.graph).compile(probe_spec));
    additional.push_back(std::move(c.graph).compile(probe_spec));
    const std::array connections{
        DomainAudioConnection{{{1}, a.output}, {{3}, c.input}},
        DomainAudioConnection{{{2}, b.output}, {{3}, c.input}}
    };
    ExecutionDomain domain(std::move(a.graph).compile(probe_spec),
                           std::move(additional), connections);
    auto in_a = domain.audio_input_buffer(a.input);
    auto in_b = domain.qualified_audio_input_buffer({{2}, b.input});
    auto out_c = domain.qualified_audio_output_buffer({{3}, c.output});
    for (FrameCount frames : {64, 17, 1, 32}) {
        run([&] {
            domain.clear_audio_inputs(frames);
            for (FrameCount i = 0; i < frames; ++i) {
                in_a(0, i) = 1;
                in_b(0, i) = 2;
            }
            domain.process(frames);
        });
        for (FrameCount i = 0; i < frames; ++i) {
            GRAFITE_CHECK(out_c(0, i) == 2);
        }
    }
    GRAFITE_CHECK(domain.frame_position() == 114);

    // Prepared delay read, wrap, write and reset use no allocation.
    GainFixture delayed_source(0.5), delayed_sink(2);
    std::vector<CompiledGraph> delayed_members;
    delayed_members.push_back(std::move(delayed_sink.graph).compile(probe_spec));
    const std::array delayed_routes{
        DomainDelayedAudioConnection{{{1}, delayed_source.output}, {{2}, delayed_sink.input}, 79}
    };
    ExecutionDomain delayed(std::move(delayed_source.graph).compile(probe_spec),
                            std::move(delayed_members), {}, delayed_routes);
    const auto source_in = delayed.audio_input_buffer(delayed_source.input);
    const auto delayed_out = delayed.qualified_audio_output_buffer({{2}, delayed_sink.output});
    FrameCount position = 0;
    for (FrameCount frames : {64, 17, 1, 32, 64, 3}) {
        run([&] {
            delayed.clear_audio_inputs(frames);
            for (FrameCount i = 0; i < frames; ++i) source_in(0, i) = 1;
            delayed.process(frames);
        });
        for (FrameCount i = 0; i < frames; ++i)
            GRAFITE_CHECK(delayed_out(0, i) == (position + i >= 79 ? 1 : 0));
        position += frames;
    }
    run([&] { delayed.reset(); });
    GRAFITE_CHECK(delayed.frame_position() == 0);

}

} // namespace grafite::test
