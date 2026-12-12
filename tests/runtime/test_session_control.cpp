// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/grafited/session_control.hpp"

#include <array>
#include <string>

namespace {
using namespace grafite;
using namespace grafite::daemon;
using E = ControlError;

template<class T>
void rejected(const ControlResult<T>& result, E expected)
{
    GRAFITE_CHECK(std::holds_alternative<E>(result));
    GRAFITE_CHECK(std::get<E>(result) == expected);
}

template<class T>
T accepted(const ControlResult<T>& result)
{
    GRAFITE_CHECK(std::holds_alternative<T>(result));
    return std::get<T>(result);
}

void exercise(const std::string& path)
{
    SessionRuntime s(path);
    SessionEmergency emergency(s);
    const auto frames = s.definition.processing.max_block_size;
    SessionControl::Mute mute(emergency, frames, frames, s.inputs, s.outputs);
    SessionControl control(s, emergency, mute);
    const ScalarAddress gain{"voice", "parameters", "master_gain"};
    const session::ParameterAddress key{"voice", "parameters", "master_gain"};
    const std::array<std::uint8_t, 3> note{0x90, 69, 100};
    const std::array<std::uint8_t, 3> invalid{0x90, 69, 128};

    rejected(control.set_parameter({"voice", "parameters", "missing"}, 0.1),
             E::unknown_parameter);
    rejected(control.set_parameter(gain, 5.0), E::parameter_out_of_range);
    rejected(control.set_parameter(gain, 0.125), E::clock_unavailable);
    GRAFITE_CHECK(s.requested.at(key) == 0.04);
    rejected(control.midi("missing", note), E::unknown_or_non_midi_queue);
    rejected(control.midi("parameter_control", note), E::unknown_or_non_midi_queue);
    rejected(control.midi("keyboard", invalid), E::invalid_midi);
    rejected(control.midi("keyboard", note), E::clock_unavailable);
    rejected(control.panic_state("missing", "synth"), E::unknown_graph);
    rejected(control.request_panic("voice", "missing"), E::unknown_module);
    rejected(control.cancel_state("missing"), E::unknown_queue);
    rejected(control.request_cancel("parameter_control"), E::emergency_unsupported);
    rejected(control.cancel_state("parameter_control"), E::emergency_unsupported);

    GRAFITE_CHECK(accepted(control.panic_state("voice", "synth")).request_id == 0);
    const auto panic = accepted(control.request_panic("voice", "synth"));
    const auto cancel = accepted(control.request_cancel("keyboard"));
    GRAFITE_CHECK(accepted(control.panic_state("voice", "synth")).pending());
    GRAFITE_CHECK(accepted(control.cancel_state("keyboard")).pending());
    const auto muted = accepted(control.request_mute(true));
    GRAFITE_CHECK(accepted(control.request_mute(true)).request_id == muted.request_id);

    AudioBuffer audio(2, frames);
    std::array<AudioBufferView, 1> outputs{audio.view()};
    mute.process({}, outputs, frames);
    const auto p = accepted(control.panic_state("voice", "synth"));
    const auto c = accepted(control.cancel_state("keyboard"));
    GRAFITE_CHECK(!p.pending() && p.completed_id == panic.request_id && p.batches == 1);
    GRAFITE_CHECK(!c.pending() && c.completed_id == cancel.request_id && c.batches == 1);
    GRAFITE_CHECK(mute.state().completed_muted && !mute.state().pending());

    // Refresh the actual software clock immediately before arrival-based
    // submission; no hardware, sleeps or wall-clock timing assertion.
    mute.process({}, outputs, frames);
    (void)accepted(control.set_parameter(gain, 0.125));
    GRAFITE_CHECK(s.requested.at(key) == 0.125);
    rejected(control.set_parameter(gain, 5.0), E::parameter_out_of_range);
    GRAFITE_CHECK(s.requested.at(key) == 0.125);
    (void)accepted(control.midi("keyboard", note));
    const auto unmuted = accepted(control.request_mute(false));
    GRAFITE_CHECK(unmuted.request_id != muted.request_id);
    mute.process({}, outputs, frames);
    GRAFITE_CHECK(!mute.state().completed_muted && !mute.state().pending());
}

void native_ownership(const std::string& path)
{
    SessionRuntime s(path, {{"keyboard", 7}});
    SessionEmergency emergency(s);
    const auto frames = s.definition.processing.max_block_size;
    SessionControl::Mute mute(emergency, frames, frames, s.inputs, s.outputs);
    SessionControl control(s, emergency, mute);
    const std::array<std::uint8_t, 3> note{0x90, 69, 100};
    GRAFITE_CHECK(control.midi_access("keyboard") == E::native_midi_owned);
    rejected(control.midi("keyboard", note), E::native_midi_owned);
    GRAFITE_CHECK(accepted(control.request_cancel("keyboard")).request_id == 1);
}
} // namespace

int main(int argc, char** argv)
{
    GRAFITE_CHECK(argc == 2);
    exercise(argv[1]);
    native_ownership(argv[1]);
}
