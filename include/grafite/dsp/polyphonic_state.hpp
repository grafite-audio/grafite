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

#ifndef GRAFITE_DSP_POLYPHONIC_STATE_HPP
#define GRAFITE_DSP_POLYPHONIC_STATE_HPP

#include <cstdint>
#include <vector>

#include "grafite/control/parameter.hpp"
#include "grafite/core/types.hpp"
#include "grafite/dsp/voice_allocator.hpp"

namespace grafite::dsp {

struct ParameterTargetState {
    ParameterId id;
    double target = 0;
};

struct LogicalVoiceState {
    VoicePhase phase = VoicePhase::idle;
    std::uint8_t note = 0, velocity = 0;
    bool pressed = false;
    std::size_t graph_id = 0;
    FrameCount blend_remaining = 0, attack_remaining = 0;
};

struct AuxiliaryVoiceState {
    std::size_t graph_id = 0;
    FrameCount remaining = 0;
    std::uint8_t note = 0, velocity = 0;
    Sample frequency = 0;
};

/// One coherent instrument state, published at the end of a process call.
/// Frame end is exclusive on the DSP timeline; reset publications are marked
/// explicitly. IDs are local to the instrument and graph IDs to its prepare
/// epoch. Parameter values are targets; only master_gain_effective is the
/// actual smoothed scalar. Child effective values are voice-specific.
struct PolyphonicState {
    std::uint64_t sequence = 0;
    FrameIndex frame_end = 0;
    bool reset = true, sustain = false;
    Sample wheel = 0, bend = 0;
    double master_gain_effective = 0;
    VoiceAllocationStats allocation;
    std::uint64_t mapped_cc = 0;
    std::uint64_t stolen_debt = 0, sample_blends = 0, overlaps = 0,
                  overlap_fallbacks = 0;
    std::size_t peak_tails = 0, active_tails = 0, pending_transitions = 0;
    std::vector<ParameterTargetState> parameters;
    std::vector<LogicalVoiceState> voices;
    std::vector<AuxiliaryVoiceState> tails;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_POLYPHONIC_STATE_HPP
