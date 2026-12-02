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
#include "grafite/dsp/adsr.hpp"
#include "grafite/dsp/control_math.hpp"
#include "grafite/dsp/lfo.hpp"
#include "grafite/dsp/vca.hpp"
#include "grafite/dsp/gain.hpp"
#include "grafite/dsp/midi_note_controller.hpp"
#include "grafite/dsp/oscillator.hpp"
#include "grafite/dsp/state_variable_filter.hpp"

namespace grafite::examples {

enum class Modulation { off, vibrato, tremolo, wah, all, wheel };

/// Application wiring, not a mandatory core instrument abstraction.
inline void connect_monophonic_voice(Graph& graph, GraphEventInputId midi,
    GraphAudioOutputId output, unsigned channel = 0, double gain = 0.1,
    dsp::AdsrSpec adsr = {}, dsp::Waveform waveform = dsp::Waveform::sine,
    std::optional<dsp::SvfSpec> filter = std::nullopt,
    Modulation modulation = Modulation::off, double bend_range = 2)
{
    using dsp::ControlMathNode;
    using dsp::ControlOperation;
    const bool vibrato = modulation == Modulation::vibrato ||
                         modulation == Modulation::all ||
                         modulation == Modulation::wheel;
    const bool tremolo = modulation == Modulation::tremolo ||
                         modulation == Modulation::all;
    const bool wah = modulation == Modulation::wah ||
                     modulation == Modulation::all;
    if (wah && !filter) {
        throw std::invalid_argument("Wah requires an active filter");
    }
    auto& notes = graph.add_node<dsp::MidiNoteController>(channel, bend_range);
    auto& oscillator = graph.add_node<dsp::OscillatorNode>(2, waveform);
    auto& envelope = graph.add_node<dsp::AdsrNode>(adsr);
    auto& velocity = graph.add_node<ControlMathNode>(ControlOperation::multiply);
    auto& vca = graph.add_node<dsp::VcaNode>(2);
    auto& level = graph.add_node<dsp::GainNode>(2, gain);
    graph.connect(midi, notes, EventInputIndex{0});
    graph.connect(notes, AudioOutputIndex{1}, envelope, AudioInputIndex{0});
    graph.connect(notes, AudioOutputIndex{6}, envelope, AudioInputIndex{1});
    graph.connect(envelope, AudioOutputIndex{0}, velocity, AudioInputIndex{0});
    graph.connect(notes, AudioOutputIndex{2}, velocity, AudioInputIndex{1});

    if (vibrato) {
        auto& lfo = graph.add_node<dsp::LfoNode>(5);
        auto& ratio = graph.add_node<ControlMathNode>(
            ControlOperation::add, 0.02, 1);
        auto& pitch = graph.add_node<ControlMathNode>(ControlOperation::multiply);
        if (modulation == Modulation::wheel) {
            auto& depth = graph.add_node<ControlMathNode>(
                ControlOperation::multiply);
            graph.connect(lfo, AudioOutputIndex{0}, depth, AudioInputIndex{0});
            graph.connect(notes, AudioOutputIndex{3}, depth, AudioInputIndex{1});
            graph.connect(depth, AudioOutputIndex{0}, ratio, AudioInputIndex{0});
        } else {
            graph.connect(lfo, AudioOutputIndex{0}, ratio, AudioInputIndex{0});
        }
        graph.connect(notes, AudioOutputIndex{0}, pitch, AudioInputIndex{0});
        graph.connect(ratio, AudioOutputIndex{0}, pitch, AudioInputIndex{1});
        graph.connect(pitch, AudioOutputIndex{0}, oscillator, AudioInputIndex{0});
    } else {
        graph.connect(notes, AudioOutputIndex{0}, oscillator, AudioInputIndex{0});
    }
    if (filter) {
        auto& svf = graph.add_node<dsp::StateVariableFilterNode>(2, *filter);
        graph.connect(oscillator, AudioOutputIndex{0}, svf, AudioInputIndex{0});
        graph.connect(svf, AudioOutputIndex{0}, vca, AudioInputIndex{0});
        if (wah) {
            auto& lfo = graph.add_node<dsp::LfoNode>(2);
            auto& depth = graph.add_node<ControlMathNode>(
                ControlOperation::add, 0.8 * filter->cutoff, 0);
            graph.connect(lfo, AudioOutputIndex{0}, depth, AudioInputIndex{0});
            graph.connect(depth, AudioOutputIndex{0}, svf, AudioInputIndex{1});
        }
    } else {
        graph.connect(oscillator, AudioOutputIndex{0}, vca, AudioInputIndex{0});
    }
    if (tremolo) {
        auto& lfo = graph.add_node<dsp::LfoNode>(4);
        auto& depth = graph.add_node<ControlMathNode>(
            ControlOperation::add, 0.4, 0.6);
        auto& amplitude = graph.add_node<ControlMathNode>(
            ControlOperation::multiply);
        graph.connect(lfo, AudioOutputIndex{0}, depth, AudioInputIndex{0});
        graph.connect(velocity, AudioOutputIndex{0}, amplitude, AudioInputIndex{0});
        graph.connect(depth, AudioOutputIndex{0}, amplitude, AudioInputIndex{1});
        graph.connect(amplitude, AudioOutputIndex{0}, vca, AudioInputIndex{1});
    } else {
        graph.connect(velocity, AudioOutputIndex{0}, vca, AudioInputIndex{1});
    }
    graph.connect(vca, AudioOutputIndex{0}, level, AudioInputIndex{0});
    graph.connect(level, AudioOutputIndex{0}, output);
}

}  // namespace grafite::examples

#endif  // GRAFITE_EXAMPLE_MONOPHONIC_VOICE_HPP
