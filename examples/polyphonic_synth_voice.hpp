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

/// Wire independent stereo voices using the same DSP as the mono example.
/// Configuration is captured by value and instantiated during prepare().
inline dsp::PolyphonicVoiceNode& connect_polyphonic_voice(
    Graph& graph, GraphEventInputId midi, GraphAudioOutputId output,
    std::size_t voices = 8, unsigned channel = 0, double gain = 0.1,
    dsp::AdsrSpec adsr = {}, dsp::Waveform waveform = dsp::Waveform::sine,
    std::optional<dsp::SvfSpec> filter = std::nullopt,
    Modulation modulation = Modulation::off, double bend_range = 2)
{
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
        }, voices, 2, channel, gain, bend_range);
    graph.connect(midi, poly, EventInputIndex{0});
    graph.connect(poly, AudioOutputIndex{0}, output);
    return poly;
}

}  // namespace grafite::examples

#endif  // GRAFITE_EXAMPLE_POLYPHONIC_SYNTH_VOICE_HPP
