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

#ifndef GRAFITE_EXAMPLE_MONOPHONIC_VOICE_HPP
#define GRAFITE_EXAMPLE_MONOPHONIC_VOICE_HPP

#include <optional>

#include "grafite/core/graph.hpp"
#include "grafite/dsp/envelope.hpp"
#include "grafite/dsp/gain.hpp"
#include "grafite/dsp/midi_note_controller.hpp"
#include "grafite/dsp/oscillator.hpp"
#include "grafite/dsp/state_variable_filter.hpp"

namespace grafite::examples {

/// Application wiring, not a mandatory core instrument abstraction.
inline void connect_monophonic_voice(Graph& graph, GraphEventInputId midi,
    GraphAudioOutputId output, unsigned channel = 0, double gain = 0.1,
    dsp::AdsrSpec adsr = {}, dsp::Waveform waveform = dsp::Waveform::sine,
    std::optional<dsp::SvfSpec> filter = std::nullopt)
{
    auto& notes = graph.add_node<dsp::MidiNoteController>(channel);
    auto& oscillator = graph.add_node<dsp::OscillatorNode>(2, waveform);
    auto& envelope = graph.add_node<dsp::EnvelopeNode>(2, adsr);
    auto& level = graph.add_node<dsp::GainNode>(2, gain);
    graph.connect(midi, notes, EventInputIndex{0});
    graph.connect(notes, AudioOutputIndex{0}, oscillator, AudioInputIndex{0});
    graph.connect(notes, AudioOutputIndex{1}, envelope, AudioInputIndex{1});
    graph.connect(notes, AudioOutputIndex{2}, envelope, AudioInputIndex{2});
    if (filter) {
        auto& svf = graph.add_node<dsp::StateVariableFilterNode>(2, *filter);
        graph.connect(oscillator, AudioOutputIndex{0}, svf, AudioInputIndex{0});
        graph.connect(svf, AudioOutputIndex{0}, envelope, AudioInputIndex{0});
    } else {
        graph.connect(oscillator, AudioOutputIndex{0}, envelope,
                      AudioInputIndex{0});
    }
    graph.connect(envelope, AudioOutputIndex{0}, level, AudioInputIndex{0});
    graph.connect(level, AudioOutputIndex{0}, output);
}

}  // namespace grafite::examples

#endif  // GRAFITE_EXAMPLE_MONOPHONIC_VOICE_HPP
