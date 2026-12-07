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

#ifndef GRAFITE_APP_RECIPE_MONOPHONIC_VOICE_HPP
#define GRAFITE_APP_RECIPE_MONOPHONIC_VOICE_HPP

#include "grafite/dsp/gain.hpp"
#include "grafite/dsp/midi_note_controller.hpp"
#include "synthesis_voice.hpp"

namespace grafite::app::synthesis {

/// Application wiring, not a mandatory core instrument abstraction.
struct MonophonicVoice {
    dsp::MidiNoteController& notes;
    dsp::AdsrNode& envelope;
};

inline MonophonicVoice connect_monophonic_voice(Graph& graph, GraphEventInputId midi,
    GraphAudioOutputId output, unsigned channel = 0, double gain = 0.1,
    dsp::AdsrSpec adsr = {}, dsp::Waveform waveform = dsp::Waveform::sine,
    std::optional<dsp::SvfSpec> filter = std::nullopt,
    Modulation modulation = Modulation::off, double bend_range = 2,
    double smoothing_seconds = 0)
{
    auto& notes = graph.add_node<dsp::MidiNoteController>(channel, bend_range, smoothing_seconds);
    graph.connect(midi, notes, EventInputIndex{0});
    const auto voice = connect_synthesis_voice(graph,
        [&](VoiceControl control, Node& destination, AudioInputIndex input) {
            AudioOutputIndex source;
            switch (control) {
            case VoiceControl::frequency: source = AudioOutputIndex{0}; break;
            case VoiceControl::gate: source = AudioOutputIndex{1}; break;
            case VoiceControl::velocity: source = AudioOutputIndex{2}; break;
            case VoiceControl::wheel: source = AudioOutputIndex{3}; break;
            case VoiceControl::kill: source = AudioOutputIndex{6}; break;
            }
            graph.connect(notes, source, destination, input);
        }, true, adsr, waveform, filter, modulation, smoothing_seconds);
    auto& level = graph.add_node<dsp::GainNode>(2, gain, smoothing_seconds);
    graph.connect(voice.audio, AudioOutputIndex{0}, level, AudioInputIndex{0});
    graph.connect(level, AudioOutputIndex{0}, output);
    return {notes, voice.envelope};
}

}  // namespace grafite::app::synthesis

#endif  // GRAFITE_APP_RECIPE_MONOPHONIC_VOICE_HPP
