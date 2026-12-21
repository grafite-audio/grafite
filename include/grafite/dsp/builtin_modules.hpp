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

#ifndef GRAFITE_DSP_BUILTIN_MODULES_HPP
#define GRAFITE_DSP_BUILTIN_MODULES_HPP

#include <limits>

#include "grafite/core/module_registry.hpp"
#include "grafite/dsp/adsr.hpp"
#include "grafite/dsp/control_math.hpp"
#include "grafite/dsp/crossfade.hpp"
#include "grafite/dsp/pitch_modulation.hpp"
#include "grafite/dsp/dynamic_oscillator.hpp"
#include "grafite/dsp/gain.hpp"
#include "grafite/dsp/frequency_source.hpp"
#include "grafite/dsp/frequency_tracking.hpp"
#include "grafite/dsp/lfo.hpp"
#include "grafite/dsp/linear_ladder.hpp"
#include "grafite/dsp/nonlinear_ladder.hpp"
#include "grafite/dsp/oversampled_ladder.hpp"
#include "grafite/dsp/noise.hpp"
#include "grafite/dsp/signal_enable.hpp"
#include "grafite/dsp/signal_clamp.hpp"
#include "grafite/dsp/midi_note_controller.hpp"
#include "grafite/dsp/pitch_scale.hpp"
#include "grafite/dsp/modulation_depth.hpp"
#include "grafite/dsp/oscillator.hpp"
#include "grafite/dsp/state_variable_filter.hpp"
#include "grafite/dsp/vca.hpp"

namespace grafite::dsp {

namespace detail {

inline double number(const ModuleConfig& c, const char* key)
{
    return std::get<double>(c.at(key));
}

inline const std::string& choice(const ModuleConfig& c, const char* key)
{
    return std::get<std::string>(c.at(key));
}

inline ChannelCount channels(const ModuleConfig& c)
{
    const auto n = std::get<std::int64_t>(c.at("channels"));
    if (n <= 0 || static_cast<std::uint64_t>(n) >
        std::numeric_limits<ChannelCount>::max()) {
        throw std::invalid_argument("Invalid channel count");
    }
    return static_cast<ChannelCount>(n);
}

// Single source of constructor recipes for the low-level registry and
// the coordinated session catalog.
template<class Registry>
inline void register_builtin_module_recipes(Registry& registry)
{
    using detail::number;
    using detail::choice;
    using detail::channels;
    const ModuleOption channel_option{"channels", std::int64_t{1}, {}};
    const ModuleOption smoothing{"smoothing_seconds", 0.0, {}};

    registry.register_module({"grafite.gain", "Gain", {
        channel_option, {"initial_gain", 1.0, {}}, smoothing}},
        [](const ModuleConfig& c) {
            return std::make_unique<GainNode>(channels(c),
                number(c, "initial_gain"), number(c, "smoothing_seconds"));
        });

    registry.register_module({"grafite.signal_enable", "Signal enable", {
        channel_option, {"enabled", 1.0, {}},
        {"transition_seconds", SignalEnableNode::default_transition_seconds, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<SignalEnableNode>(channels(c),
                number(c, "enabled"), number(c, "transition_seconds"));
        });

    registry.register_module({"grafite.signal_clamp", "Signal clamp", {
        channel_option}}, [](const ModuleConfig& c) {
            return std::make_unique<SignalClampNode>(channels(c));
        });

    registry.register_module({"grafite.oscillator", "Oscillator", {
        channel_option, {"waveform", std::string("sine"),
            {"sine", "triangle", "saw", "square"}}}},
        [](const ModuleConfig& c) {
            const auto& wave = choice(c, "waveform");
            const auto waveform = wave == "sine" ? Waveform::sine :
                wave == "triangle" ? Waveform::triangle :
                wave == "saw" ? Waveform::saw : Waveform::square;
            return std::make_unique<OscillatorNode>(channels(c), waveform);
        });

    registry.register_module({"grafite.dynamic_oscillator", "Dynamic oscillator", {
        channel_option, {"waveform", std::string("sine"),
            std::vector<std::string>(dynamic_waveform_keys.begin(),
                                     dynamic_waveform_keys.end())},
        {"transition_seconds", DynamicOscillatorNode::default_transition_seconds, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<DynamicOscillatorNode>(channels(c),
                dynamic_waveform_from_key(choice(c, "waveform")),
                number(c, "transition_seconds"));
        });

    registry.register_module({"grafite.noise", "Noise", {
        {"color", std::string("white"), {"white", "pink"}},
        {"seed", std::int64_t{1}, {}},
        {"transition_seconds", NoiseNode::default_transition_seconds, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<NoiseNode>(
                choice(c, "color") == "white" ? NoiseColor::white : NoiseColor::pink,
                std::get<std::int64_t>(c.at("seed")),
                number(c, "transition_seconds"));
        });

    registry.register_module({"grafite.frequency_source", "Frequency source", {
        {"mode", 0.0, {}}, {"frequency", 440.0, {}}, {"range", 0.0, {}},
        {"low_ratio", FrequencySourceNode::default_low_ratio, {}},
        {"smoothing_seconds", FrequencySourceNode::default_smoothing_seconds, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<FrequencySourceNode>(number(c, "mode"),
                number(c, "frequency"), number(c, "range"), number(c, "low_ratio"),
                number(c, "smoothing_seconds"));
        });

    registry.register_module({"grafite.pitch_scale", "Pitch scale", {
        {"range", 3.0, {}}, {"cents", 0.0, {}},
        {"smoothing_seconds", 0.02, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<PitchScaleNode>(number(c, "range"),
                number(c, "cents"), number(c, "smoothing_seconds"));
        });

    registry.register_module({"grafite.vca", "VCA", {channel_option}},
        [](const ModuleConfig& c) {
            return std::make_unique<VcaNode>(channels(c));
        });

    registry.register_module({"grafite.adsr", "ADSR envelope", {
        {"attack", AdsrSpec{}.attack, {}}, {"decay", AdsrSpec{}.decay, {}},
        {"sustain", AdsrSpec{}.sustain, {}},
        {"release", AdsrSpec{}.release, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<AdsrNode>(AdsrSpec{
                number(c, "attack"), number(c, "decay"),
                number(c, "sustain"), number(c, "release")});
        });

    registry.register_module({"grafite.retrigger_adsr", "Retriggerable ADSR envelope", {
        {"attack", AdsrSpec{}.attack, {}}, {"decay", AdsrSpec{}.decay, {}},
        {"sustain", AdsrSpec{}.sustain, {}}, {"release", AdsrSpec{}.release, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<AdsrNode>(AdsrSpec{
                number(c, "attack"), number(c, "decay"),
                number(c, "sustain"), number(c, "release")}, true);
        });

    registry.register_module({"grafite.switchable_adsr", "Switchable release ADSR", {
        {"attack", AdsrSpec{}.attack, {}}, {"decay", AdsrSpec{}.decay, {}},
        {"sustain", AdsrSpec{}.sustain, {}}, {"release", AdsrSpec{}.release, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<AdsrNode>(AdsrSpec{
                number(c, "attack"), number(c, "decay"),
                number(c, "sustain"), number(c, "release")}, true, true);
        });
    registry.register_module({"grafite.release_mode", "Release mode source", {
        {"mode", 0.0, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<ReleaseModeNode>(number(c, "mode"));
        });

    const auto svf_factory = [=](const ModuleConfig& c, bool octave_modulation) {
        const auto& mode = choice(c, "mode");
        const auto filter = mode == "lowpass" ? FilterMode::lowpass :
            mode == "highpass" ? FilterMode::highpass :
            mode == "bandpass" ? FilterMode::bandpass : FilterMode::notch;
        return std::make_unique<StateVariableFilterNode>(channels(c),
            SvfSpec{filter, number(c, "cutoff"), number(c, "q")},
            number(c, "smoothing_seconds"), octave_modulation);
    };
    registry.register_module({"grafite.svf", "State variable filter", {
        channel_option, {"mode", std::string("lowpass"),
            {"lowpass", "highpass", "bandpass", "notch"}},
        {"cutoff", SvfSpec{}.cutoff, {}}, {"q", SvfSpec{}.q, {}}, smoothing}},
        [svf_factory](const ModuleConfig& c) { return svf_factory(c, false); });
    registry.register_module({"grafite.modulated_svf", "Modulated state variable filter", {
        channel_option, {"mode", std::string("lowpass"),
            {"lowpass", "highpass", "bandpass", "notch"}},
        {"cutoff", SvfSpec{}.cutoff, {}}, {"q", SvfSpec{}.q, {}}, smoothing}},
        [svf_factory](const ModuleConfig& c) { return svf_factory(c, true); });

    registry.register_module({"grafite.linear_ladder", "Linear ladder low-pass", {
        channel_option, {"cutoff", LinearLadderSpec{}.cutoff, {}},
        {"resonance", LinearLadderSpec{}.resonance, {}}, smoothing}},
        [](const ModuleConfig& c) {
            return std::make_unique<LinearLadderNode>(channels(c),
                LinearLadderSpec{number(c, "cutoff"), number(c, "resonance")},
                number(c, "smoothing_seconds"));
        });

    registry.register_module({"grafite.nonlinear_ladder", "Nonlinear ladder low-pass", {
        channel_option, {"cutoff", NonlinearLadderSpec{}.cutoff, {}},
        {"resonance", NonlinearLadderSpec{}.resonance, {}},
        {"drive", NonlinearLadderSpec{}.drive, {}}, smoothing}},
        [](const ModuleConfig& c) {
            return std::make_unique<NonlinearLadderNode>(channels(c),
                NonlinearLadderSpec{number(c, "cutoff"), number(c, "resonance"),
                                    number(c, "drive")},
                number(c, "smoothing_seconds"));
        });

    registry.register_module({"grafite.oversampled_ladder", "Oversampled ladder low-pass", {
        channel_option, {"cutoff", NonlinearLadderSpec{}.cutoff, {}},
        {"resonance", NonlinearLadderSpec{}.resonance, {}},
        {"drive", NonlinearLadderSpec{}.drive, {}}, smoothing,
        {"factor", std::int64_t{2}, {}}}},
        [](const ModuleConfig& c) {
            const auto factor = std::get<std::int64_t>(c.at("factor"));
            if (factor != 2 && factor != 4)
                throw std::invalid_argument("Oversampling factor must be 2 or 4");
            return std::make_unique<OversampledLadderNode>(channels(c),
                NonlinearLadderSpec{number(c, "cutoff"), number(c, "resonance"),
                                    number(c, "drive")},
                number(c, "smoothing_seconds"), static_cast<unsigned>(factor));
        });

    registry.register_module({"grafite.frequency_tracking", "Frequency tracking", {
        {"reference_hz", 440.0, {}}, {"depth", 0.0, {}},
        {"smoothing_seconds", 0.02, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<FrequencyTrackingNode>(
                number(c, "reference_hz"), number(c, "depth"),
                number(c, "smoothing_seconds"));
        });

    registry.register_module({"grafite.lfo", "LFO", {
        {"initial_rate", 5.0, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<LfoNode>(number(c, "initial_rate"));
        });

    registry.register_module({"grafite.control_math", "Control math", {
        {"operation", std::string("add"), {"add", "multiply"}},
        {"scale", 1.0, {}}, {"bias", 0.0, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<ControlMathNode>(
                choice(c, "operation") == "add" ? ControlOperation::add :
                    ControlOperation::multiply,
                number(c, "scale"), number(c, "bias"));
        });

    registry.register_module({"grafite.crossfade", "Linear crossfade", {
        {"mix", 0.0, {}}, {"smoothing_seconds", 0.02, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<CrossfadeNode>(number(c, "mix"),
                number(c, "smoothing_seconds"));
        });

    registry.register_module({"grafite.pitch_modulation", "Pitch modulation", {}},
        [](const ModuleConfig&) {
            return std::make_unique<PitchModulationNode>();
        });

    registry.register_module({"grafite.modulation_depth", "Modulation depth", {
        {"shape", std::string("bipolar"), {"bipolar", "ratio", "attenuation"}},
        {"initial", 0.0, {}}, {"maximum", 1.0, {}},
        {"unit", std::string("ratio"), {}}, smoothing}},
        [](const ModuleConfig& c) {
            const auto& shape = choice(c, "shape");
            const auto mode = shape == "bipolar" ? ModulationShape::bipolar :
                shape == "ratio" ? ModulationShape::ratio :
                    ModulationShape::attenuation;
            return std::make_unique<ModulationDepthNode>(mode,
                number(c, "initial"), number(c, "maximum"), choice(c, "unit"),
                number(c, "smoothing_seconds"));
        });

    registry.register_module({"grafite.retrigger_midi_note_controller", "Retriggerable MIDI notes", {
        {"channel", std::int64_t{0}, {}}, {"bend_range", 2.0, {}},
        {"velocity_smoothing_seconds", 0.0, {}}, {"glide_seconds", 0.0, {}},
        {"priority", 0.0, {}}, {"glide_mode", 0.0, {}}, {"retrigger", 0.0, {}}}},
        [](const ModuleConfig& c) {
            const auto channel = std::get<std::int64_t>(c.at("channel"));
            if (channel < 0 || channel > 15)
                throw std::invalid_argument("Invalid MIDI channel");
            return std::make_unique<MidiNoteController>(
                static_cast<unsigned>(channel), number(c, "bend_range"),
                number(c, "velocity_smoothing_seconds"), MidiArticulationSpec{
                    number(c, "glide_seconds"), number(c, "priority"),
                    number(c, "glide_mode"), number(c, "retrigger")});
        });

    registry.register_module({"grafite.articulated_midi_note_controller", "Articulated MIDI notes", {
        {"channel", std::int64_t{0}, {}}, {"bend_range", 2.0, {}},
        {"velocity_smoothing_seconds", 0.0, {}}, {"glide_seconds", 0.0, {}},
        {"priority", 0.0, {}}, {"glide_mode", 0.0, {}}}},
        [](const ModuleConfig& c) {
            const auto channel = std::get<std::int64_t>(c.at("channel"));
            if (channel < 0 || channel > 15)
                throw std::invalid_argument("Invalid MIDI channel");
            return std::make_unique<MidiNoteController>(
                static_cast<unsigned>(channel), number(c, "bend_range"),
                number(c, "velocity_smoothing_seconds"), MidiArticulationSpec{
                    number(c, "glide_seconds"), number(c, "priority"),
                    number(c, "glide_mode")});
        });

    registry.register_module({"grafite.midi_note_controller", "MIDI notes", {
        {"channel", std::int64_t{0}, {}}, {"bend_range", 2.0, {}},
        {"velocity_smoothing_seconds", 0.0, {}}}},
        [](const ModuleConfig& c) {
            const auto channel = std::get<std::int64_t>(c.at("channel"));
            if (channel < 0 || channel > 15) {
                throw std::invalid_argument("Invalid MIDI channel");
            }
            return std::make_unique<MidiNoteController>(
                static_cast<unsigned>(channel), number(c, "bend_range"),
                number(c, "velocity_smoothing_seconds"));
        });
}

}  // namespace detail

/// Explicit low-level registration, independent of the session layer.
inline void register_builtin_modules(ModuleRegistry& registry)
{
    detail::register_builtin_module_recipes(registry);
}

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_BUILTIN_MODULES_HPP
