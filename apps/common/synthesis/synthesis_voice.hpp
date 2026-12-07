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

#ifndef GRAFITE_APP_RECIPE_SYNTHESIS_VOICE_HPP
#define GRAFITE_APP_RECIPE_SYNTHESIS_VOICE_HPP

#include <optional>

#include "grafite/core/graph.hpp"
#include "grafite/dsp/adsr.hpp"
#include "grafite/dsp/control_math.hpp"
#include "grafite/dsp/lfo.hpp"
#include "grafite/dsp/modulation_depth.hpp"
#include "grafite/dsp/vca.hpp"
#include "grafite/dsp/oscillator.hpp"
#include "grafite/dsp/state_variable_filter.hpp"

namespace grafite::app::synthesis {

enum class Modulation { off, vibrato, tremolo, wah, all, wheel };

enum class VoiceControl { frequency, gate, velocity, wheel, kill };

struct SynthesisVoice {
    dsp::VcaNode& audio;
    dsp::AdsrNode& envelope;
    dsp::StateVariableFilterNode* filter = nullptr;
    dsp::LfoNode* vibrato = nullptr;
    dsp::LfoNode* tremolo = nullptr;
    dsp::LfoNode* wah = nullptr;
    dsp::ModulationDepthNode* vibrato_depth = nullptr;
    dsp::ModulationDepthNode* tremolo_depth = nullptr;
    dsp::ModulationDepthNode* wah_depth = nullptr;
};

/// Shared example-local DSP topology. The caller supplies sampled controls
/// from either a monophonic controller or an external voice boundary.
/// Kill is optional because polyphonic assignment resets the entire graph.
template <typename ConnectControl>
inline SynthesisVoice connect_synthesis_voice(Graph& graph,
    ConnectControl connect_control, bool has_kill, dsp::AdsrSpec adsr,
    dsp::Waveform waveform, std::optional<dsp::SvfSpec> filter,
    Modulation modulation, double smoothing_seconds = 0)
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
    auto& oscillator = graph.add_node<dsp::OscillatorNode>(2, waveform);
    auto& envelope = graph.add_node<dsp::AdsrNode>(adsr);
    auto& velocity = graph.add_node<ControlMathNode>(ControlOperation::multiply);
    auto& vca = graph.add_node<dsp::VcaNode>(2);
    connect_control(VoiceControl::gate, envelope, AudioInputIndex{0});
    if (has_kill) {
        connect_control(VoiceControl::kill, envelope, AudioInputIndex{1});
    }
    graph.connect(envelope, AudioOutputIndex{0}, velocity, AudioInputIndex{0});
    connect_control(VoiceControl::velocity, velocity, AudioInputIndex{1});

    SynthesisVoice voice{vca, envelope};
    if (vibrato) {
        auto& lfo = graph.add_node<dsp::LfoNode>(5);
        voice.vibrato = &lfo;
        auto& ratio = graph.add_node<dsp::ModulationDepthNode>(
            dsp::ModulationShape::ratio, 0.02, 1, "ratio", smoothing_seconds);
        voice.vibrato_depth = &ratio;
        auto& pitch = graph.add_node<ControlMathNode>(ControlOperation::multiply);
        if (modulation == Modulation::wheel) {
            auto& depth = graph.add_node<ControlMathNode>(
                ControlOperation::multiply);
            graph.connect(lfo, AudioOutputIndex{0}, depth, AudioInputIndex{0});
            connect_control(VoiceControl::wheel, depth, AudioInputIndex{1});
            graph.connect(depth, AudioOutputIndex{0}, ratio, AudioInputIndex{0});
        } else {
            graph.connect(lfo, AudioOutputIndex{0}, ratio, AudioInputIndex{0});
        }
        connect_control(VoiceControl::frequency, pitch, AudioInputIndex{0});
        graph.connect(ratio, AudioOutputIndex{0}, pitch, AudioInputIndex{1});
        graph.connect(pitch, AudioOutputIndex{0}, oscillator, AudioInputIndex{0});
    } else {
        connect_control(VoiceControl::frequency, oscillator, AudioInputIndex{0});
    }
    if (filter) {
        auto& svf = graph.add_node<dsp::StateVariableFilterNode>(2, *filter, smoothing_seconds);
        voice.filter = &svf;
        graph.connect(oscillator, AudioOutputIndex{0}, svf, AudioInputIndex{0});
        graph.connect(svf, AudioOutputIndex{0}, vca, AudioInputIndex{0});
        if (wah) {
            auto& lfo = graph.add_node<dsp::LfoNode>(2);
            voice.wah = &lfo;
            auto& depth = graph.add_node<dsp::ModulationDepthNode>(
                dsp::ModulationShape::bipolar, 0.8 * filter->cutoff, 20000, "Hz",
                smoothing_seconds);
            voice.wah_depth = &depth;
            graph.connect(lfo, AudioOutputIndex{0}, depth, AudioInputIndex{0});
            graph.connect(depth, AudioOutputIndex{0}, svf, AudioInputIndex{1});
        }
    } else {
        graph.connect(oscillator, AudioOutputIndex{0}, vca, AudioInputIndex{0});
    }
    if (tremolo) {
        auto& lfo = graph.add_node<dsp::LfoNode>(4);
        voice.tremolo = &lfo;
        auto& depth = graph.add_node<dsp::ModulationDepthNode>(
            dsp::ModulationShape::attenuation, 0.4, 0.5, "ratio", smoothing_seconds);
        voice.tremolo_depth = &depth;
        auto& amplitude = graph.add_node<ControlMathNode>(
            ControlOperation::multiply);
        graph.connect(lfo, AudioOutputIndex{0}, depth, AudioInputIndex{0});
        graph.connect(velocity, AudioOutputIndex{0}, amplitude, AudioInputIndex{0});
        graph.connect(depth, AudioOutputIndex{0}, amplitude, AudioInputIndex{1});
        graph.connect(amplitude, AudioOutputIndex{0}, vca, AudioInputIndex{1});
    } else {
        graph.connect(velocity, AudioOutputIndex{0}, vca, AudioInputIndex{1});
    }
    return voice;
}

}  // namespace grafite::app::synthesis

#endif  // GRAFITE_APP_RECIPE_SYNTHESIS_VOICE_HPP
