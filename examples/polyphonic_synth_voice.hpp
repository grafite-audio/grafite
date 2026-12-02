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

#ifndef GRAFITE_EXAMPLE_POLYPHONIC_SYNTH_VOICE_HPP
#define GRAFITE_EXAMPLE_POLYPHONIC_SYNTH_VOICE_HPP

#include "grafite/dsp/polyphonic_voice.hpp"
#include "synthesis_voice.hpp"

namespace grafite::examples {

// Stable example-local instrument parameter IDs, scoped to control port.
inline constexpr ParameterId filter_cutoff_id{10}, filter_q_id{11},
    vibrato_rate_id{20}, tremolo_rate_id{21}, wah_rate_id{22};

inline std::vector<dsp::VoiceParameterBus> synthesis_parameter_buses(
    std::optional<dsp::SvfSpec> filter, Modulation modulation)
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
    return buses;
}

/// Wire independent stereo voices using the same DSP as the mono example.
/// Configuration is captured by value and instantiated during prepare().
inline dsp::PolyphonicVoiceNode& connect_polyphonic_voice(
    Graph& graph, GraphEventInputId midi, GraphAudioOutputId output,
    std::size_t voices = 8, unsigned channel = 0, double gain = 0.1,
    dsp::AdsrSpec adsr = {}, dsp::Waveform waveform = dsp::Waveform::sine,
    std::optional<dsp::SvfSpec> filter = std::nullopt,
    Modulation modulation = Modulation::off, double bend_range = 2,
    std::optional<GraphEventInputId> control = std::nullopt)
{
    auto buses = synthesis_parameter_buses(filter, modulation);
    auto& poly = graph.add_node<dsp::PolyphonicVoiceNode>(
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
                }, false, adsr, waveform, filter, modulation);
            child.connect(voice.audio, AudioOutputIndex{0}, ports.audio);
            child.connect(voice.envelope, AudioOutputIndex{1}, ports.complete);
            std::size_t index = 0;
            // Order matches synthesis_parameter_buses().
            for (Node* receiver : {static_cast<Node*>(voice.filter),
                                  static_cast<Node*>(voice.vibrato),
                                  static_cast<Node*>(voice.tremolo),
                                  static_cast<Node*>(voice.wah)}) {
                if (receiver) {
                    child.connect(ports.parameters.at(index++), *receiver,
                                  EventInputIndex{0});
                }
            }
        }, voices, 2, channel, gain, bend_range, std::move(buses));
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

}  // namespace grafite::examples

#endif  // GRAFITE_EXAMPLE_POLYPHONIC_SYNTH_VOICE_HPP
