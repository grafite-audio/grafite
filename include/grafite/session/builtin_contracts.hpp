// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
//
// A modular C++ framework for real-time and offline audio/DSP processing.
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_BUILTIN_CONTRACTS_HPP
#define GRAFITE_SESSION_BUILTIN_CONTRACTS_HPP

#include "grafite/session/module_contract.hpp"

namespace grafite::session {

/// Companion to dsp::register_builtin_modules(). Explicit semantic names
/// for the current built-in module recipes. No factory registration
/// or dependency on DSP implementations in this header.
inline void register_builtin_contracts(ModuleContracts& contracts)
{
    contracts.add({"grafite.gain", 1, {"audio"}, {"audio"}, {"parameters"}, {}});
    contracts.add({"grafite.signal_enable", 1, {"audio"}, {"audio"}, {"parameters"}, {}});
    contracts.add({"grafite.signal_clamp", 1, {"audio"}, {"audio"}, {}, {}});
    contracts.add({"grafite.oscillator", 1, {"frequency"}, {"audio"}, {}, {}});
    contracts.add({"grafite.dynamic_oscillator", 1, {"frequency"}, {"audio"},
                   {"parameters"}, {}});
    contracts.add({"grafite.noise", 1, {}, {"signal"}, {"parameters"}, {}});
    contracts.add({"grafite.frequency_source", 1, {"frequency"}, {"frequency"},
                   {"parameters"}, {}});
    contracts.add({"grafite.pitch_scale", 1, {"frequency"}, {"frequency"},
                   {"parameters"}, {}});
    contracts.add({"grafite.vca", 1, {"audio", "gain"}, {"audio"}, {}, {}});
    contracts.add({"grafite.adsr", 1, {"gate", "kill"}, {"envelope", "complete"},
                   {"parameters"}, {}});
    contracts.add({"grafite.retrigger_adsr", 1, {"gate", "kill", "retrigger"},
                   {"envelope", "complete"}, {"parameters"}, {}});
    contracts.add({"grafite.switchable_adsr", 1,
                   {"gate", "kill", "retrigger", "release_mode"},
                   {"envelope", "complete"}, {"parameters"}, {}});
    contracts.add({"grafite.release_mode", 1, {}, {"mode"}, {"parameters"}, {}});
    contracts.add({"grafite.svf", 1, {"audio", "cutoff_cv", "q_cv"}, {"audio"},
                   {"parameters"}, {}});
    contracts.add({"grafite.modulated_svf", 1,
                   {"audio", "cutoff_cv", "q_cv", "cutoff_octaves"}, {"audio"},
                   {"parameters"}, {}});
    contracts.add({"grafite.linear_ladder", 1,
                   {"audio", "cutoff_cv", "resonance_cv", "cutoff_octaves"},
                   {"audio"}, {"parameters"}, {}});
    contracts.add({"grafite.nonlinear_ladder", 1,
                   {"audio", "cutoff_cv", "resonance_cv", "cutoff_octaves"},
                   {"audio"}, {"parameters"}, {}});
    contracts.add({"grafite.oversampled_ladder", 1,
                   {"audio", "cutoff_cv", "resonance_cv", "cutoff_octaves"},
                   {"audio"}, {"parameters"}, {}});
    contracts.add({"grafite.frequency_tracking", 1, {"frequency"}, {"octaves"},
                   {"parameters"}, {}});
    contracts.add({"grafite.lfo", 1, {}, {"signal"}, {"parameters"}, {}});
    contracts.add({"grafite.control_math", 1, {"a", "b"}, {"signal"}, {}, {}});
    contracts.add({"grafite.crossfade", 1, {"a", "b"}, {"signal"}, {"parameters"}, {}});
    contracts.add({"grafite.pitch_modulation", 1, {"frequency", "semitones"},
                   {"frequency"}, {}, {}});
    contracts.add({"grafite.modulation_depth", 1, {"signal"}, {"signal"},
                   {"parameters"}, {}});
    contracts.add({"grafite.retrigger_midi_note_controller", 1, {},
                   {"frequency", "gate", "velocity", "wheel", "bend",
                    "sustain", "kill", "retrigger"}, {"midi", "parameters"}, {}});
    contracts.add({"grafite.articulated_midi_note_controller", 1, {},
                   {"frequency", "gate", "velocity", "wheel", "bend",
                    "sustain", "kill"}, {"midi", "parameters"}, {}});
    contracts.add({"grafite.midi_note_controller", 1, {},
                   {"frequency", "gate", "velocity", "wheel", "bend",
                    "sustain", "kill"}, {"midi"}, {}});
}

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_BUILTIN_CONTRACTS_HPP
