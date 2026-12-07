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

#ifndef GRAFITE_APP_RECIPE_POLYPHONIC_SYNTH_VOICE_HPP
#define GRAFITE_APP_RECIPE_POLYPHONIC_SYNTH_VOICE_HPP

#include "grafite/dsp/polyphonic_voice.hpp"
#include "synthesis_voice.hpp"

namespace grafite::app::synthesis {

// Stable example-local instrument parameter IDs, scoped to control port.
inline constexpr ParameterId filter_cutoff_id{10}, filter_q_id{11},
    vibrato_rate_id{20}, tremolo_rate_id{21}, wah_rate_id{22},
    attack_id{30}, decay_id{31}, sustain_id{32}, release_id{33},
    vibrato_depth_id{40}, tremolo_depth_id{41}, wah_depth_id{42};

inline std::vector<dsp::VoiceParameterBus> synthesis_parameter_buses(
    std::optional<dsp::SvfSpec> filter, Modulation modulation,
    dsp::AdsrSpec adsr = {})
{
    std::vector<dsp::VoiceParameterBus> buses;
    if (filter) {
        buses.push_back({"Filter", {
            {{filter_cutoff_id, "filter_cutoff", "Filter cutoff", "Hz",
              5, 20000, filter->cutoff}, dsp::StateVariableFilterNode::cutoff_id},
            {{filter_q_id, "filter_q", "Filter Q", "ratio",
              0.1, 10, filter->q}, dsp::StateVariableFilterNode::q_id}
        }});
    }
    const auto lfo = [&](const char* name, ParameterId id, const char* key,
                         const char* label, double rate) {
        buses.push_back({name, {{{id, key, label, "Hz", 0, 100, rate},
                                 dsp::LfoNode::rate_id}}});
    };
    if (modulation == Modulation::vibrato || modulation == Modulation::all ||
        modulation == Modulation::wheel) {
        lfo("Vibrato", vibrato_rate_id, "vibrato_rate", "Vibrato rate", 5);
    }
    if (modulation == Modulation::tremolo || modulation == Modulation::all) {
        lfo("Tremolo", tremolo_rate_id, "tremolo_rate", "Tremolo rate", 4);
    }
    if (modulation == Modulation::wah || modulation == Modulation::all) {
        lfo("Wah", wah_rate_id, "wah_rate", "Wah rate", 2);
    }
    dsp::VoiceParameterBus envelope{"Envelope", {}};
    const std::array<ParameterId, 4> ids{attack_id, decay_id, sustain_id, release_id};
    auto schema = dsp::AdsrNode::descriptors(adsr);
    for (std::size_t i = 0; i < schema.size(); ++i) {
        const auto child_id = schema[i].id;
        schema[i].id = ids[i];
        envelope.routes.push_back({std::move(schema[i]), child_id});
    }
    buses.push_back(std::move(envelope));
    const auto depth = [&](const char* name, ParameterId id, const char* key,
                           const char* label, const char* unit,
                           double maximum, double initial) {
        buses.push_back({name, {{{id, key, label, unit, 0, maximum, initial},
                                 dsp::ModulationDepthNode::depth_id}}});
    };
    if (modulation == Modulation::vibrato || modulation == Modulation::all ||
        modulation == Modulation::wheel) {
        depth("Vibrato depth", vibrato_depth_id, "vibrato_depth",
              "Vibrato depth", "ratio", 1, 0.02);
    }
    if (modulation == Modulation::tremolo || modulation == Modulation::all) {
        depth("Tremolo depth", tremolo_depth_id, "tremolo_depth",
              "Tremolo depth", "ratio", 0.5, 0.4);
    }
    if (modulation == Modulation::wah || modulation == Modulation::all) {
        if (!filter) throw std::invalid_argument("Wah requires an active filter");
        depth("Wah depth", wah_depth_id, "wah_depth", "Wah depth",
              "Hz", 20000, 0.8 * filter->cutoff);
    }
    return buses;
}

/// Construct independent stereo voices using the same DSP as the mono
/// example. Configuration is captured by value; preparation builds slots.
inline std::unique_ptr<dsp::PolyphonicVoiceNode> make_polyphonic_voice(
    std::size_t voices = 8, unsigned channel = 0, double gain = 0.1,
    dsp::AdsrSpec adsr = {}, dsp::Waveform waveform = dsp::Waveform::sine,
    std::optional<dsp::SvfSpec> filter = std::nullopt,
    Modulation modulation = Modulation::off, double bend_range = 2,
    double smoothing_seconds = 0, dsp::VoiceMix mix = dsp::VoiceMix::capacity,
    double steal_seconds = 0, dsp::VoiceOverlapSpec overlap = {})
{
    auto buses = synthesis_parameter_buses(filter, modulation, adsr);
    return std::make_unique<dsp::PolyphonicVoiceNode>(
        [=](Graph& child, const dsp::VoiceGraphPorts& ports) {
            const auto voice = connect_synthesis_voice(child,
                [&](VoiceControl control, Node& destination,
                    AudioInputIndex input) {
                    GraphAudioInputId source;
                    switch (control) {
                    case VoiceControl::frequency: source = ports.frequency; break;
                    case VoiceControl::gate: source = ports.gate; break;
                    case VoiceControl::velocity: source = ports.velocity; break;
                    case VoiceControl::wheel: source = ports.wheel; break;
                    case VoiceControl::kill:
                        throw std::logic_error("Unexpected polyphonic kill port");
                    }
                    child.connect(source, destination, input);
                }, false, adsr, waveform, filter, modulation, smoothing_seconds);
            child.connect(voice.audio, AudioOutputIndex{0}, ports.audio);
            child.connect(voice.envelope, AudioOutputIndex{1}, ports.complete);
            std::size_t index = 0;
            // Order matches synthesis_parameter_buses().
            for (Node* receiver : {static_cast<Node*>(voice.filter),
                                  static_cast<Node*>(voice.vibrato),
                                  static_cast<Node*>(voice.tremolo),
                                  static_cast<Node*>(voice.wah),
                                  static_cast<Node*>(&voice.envelope),
                                  static_cast<Node*>(voice.vibrato_depth),
                                  static_cast<Node*>(voice.tremolo_depth),
                                  static_cast<Node*>(voice.wah_depth)}) {
                if (receiver) {
                    child.connect(ports.parameters.at(index++), *receiver,
                                  EventInputIndex{0});
                }
            }
        }, voices, 2, channel, gain, bend_range, std::move(buses), smoothing_seconds,
           mix, steal_seconds, overlap);
}

/// Preserve the original programmatic graph API for native examples.
inline dsp::PolyphonicVoiceNode& connect_polyphonic_voice(
    Graph& graph, GraphEventInputId midi, GraphAudioOutputId output,
    std::size_t voices = 8, unsigned channel = 0, double gain = 0.1,
    dsp::AdsrSpec adsr = {}, dsp::Waveform waveform = dsp::Waveform::sine,
    std::optional<dsp::SvfSpec> filter = std::nullopt,
    Modulation modulation = Modulation::off, double bend_range = 2,
    std::optional<GraphEventInputId> control = std::nullopt,
    double smoothing_seconds = 0, dsp::VoiceMix mix = dsp::VoiceMix::capacity,
    double steal_seconds = 0, dsp::VoiceOverlapSpec overlap = {})
{
    auto instance = make_polyphonic_voice(voices, channel, gain, adsr,
        waveform, filter, modulation, bend_range, smoothing_seconds, mix,
        steal_seconds, overlap);
    auto& poly = *instance;
    graph.adopt_node(std::move(instance));
    graph.connect(midi, poly, dsp::PolyphonicVoiceNode::midi_input);
    if (control) {
        graph.connect(*control, poly, dsp::PolyphonicVoiceNode::parameter_input);
        for (const auto& descriptor :
             poly.parameter_descriptors(dsp::PolyphonicVoiceNode::parameter_input)) {
            graph.expose_parameter(*control, descriptor);
        }
    }
    graph.connect(poly, AudioOutputIndex{0}, output);
    return poly;
}

}  // namespace grafite::app::synthesis

#endif  // GRAFITE_APP_RECIPE_POLYPHONIC_SYNTH_VOICE_HPP
