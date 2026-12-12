// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/grafited/session_control.hpp"

#include <algorithm>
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

const ScalarDescriptor& master_gain(const GraphParameters& state)
{
    const auto it = std::find_if(state.parameters.begin(), state.parameters.end(),
        [](const auto& d) { return d.input == "parameters" && d.key == "master_gain"; });
    GRAFITE_CHECK(it != state.parameters.end());
    return *it;
}

const QueueDescriptor& queue_named(const std::vector<QueueDescriptor>& queues,
                                   const std::string& id)
{
    const auto it = std::find_if(queues.begin(), queues.end(),
        [&](const auto& q) { return q.id == id; });
    GRAFITE_CHECK(it != queues.end());
    return *it;
}

void exercise(const std::string& path)
{
    SessionRuntime s(path);
    SessionEmergency emergency(s);
    const auto frames = s.definition.processing.max_block_size;
    SessionAppliedState applied(s, emergency, frames);
    SessionControl::Mute mute(applied, frames, frames, s.inputs, s.outputs);
    SessionControl control(s, emergency, applied, mute);
    const ScalarAddress gain{"voice", "parameters", "master_gain"};
    const session::ParameterAddress key{"voice", "parameters", "master_gain"};
    const std::array<std::uint8_t, 3> note{0x90, 69, 100};
    const std::array<std::uint8_t, 3> invalid{0x90, 69, 128};

    const auto status = control.status();
    GRAFITE_CHECK(status.sample_rate == 48000 && status.max_block == frames);
    GRAFITE_CHECK(status.graph_count == 1 && !status.frame);
    GRAFITE_CHECK(!status.mute.pending() && !status.mute.requested_muted);
    const auto info = control.describe_session();
    GRAFITE_CHECK(info.id == "poly_voice" && info.schema_version == 2);
    GRAFITE_CHECK(info.audio_inputs.empty() && info.audio_outputs.size() == 1);
    const auto& bus = info.audio_outputs.front();
    GRAFITE_CHECK(bus.id == "main" && bus.graph == "voice" &&
                  bus.port == "stereo" && bus.channels == 2);
    const auto graphs = control.graphs();
    GRAFITE_CHECK(graphs.size() == 1 && graphs[0].id == "voice");
    const auto modules = accepted(control.modules("voice"));
    GRAFITE_CHECK(modules.size() == 1 && modules[0].id == "synth" &&
                  modules[0].panic_supported);
    rejected(control.modules("missing"), E::unknown_graph);
    rejected(control.parameters("missing"), E::unknown_graph);
    const auto queues = control.queues();
    GRAFITE_CHECK(queues.size() == 2);
    const auto& midi = queue_named(queues, "keyboard");
    GRAFITE_CHECK(midi.graph == "voice" && midi.input == "midi" && midi.capacity == 256);
    GRAFITE_CHECK(midi.kind == QueueKind::raw_midi && midi.source == QueueSource::service);
    GRAFITE_CHECK(midi.midi && !midi.parameter && midi.midi_writable &&
                  midi.cancel_supported && midi.native_indices.empty());
    const auto& scalar = queue_named(queues, "parameter_control");
    GRAFITE_CHECK(scalar.kind == QueueKind::parameter && scalar.parameter &&
                  !scalar.midi && !scalar.midi_writable && !scalar.cancel_supported);
    const auto initial = accepted(control.parameters("voice"));
    GRAFITE_CHECK(initial.applied_sequence == 0 && !initial.applied_frame_end);
    GRAFITE_CHECK(master_gain(initial).requested == 0.04 &&
                  master_gain(initial).writable && !master_gain(initial).applied);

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
    const auto first = accepted(control.parameters("voice"));
    GRAFITE_CHECK(first.applied_sequence == 1 && first.applied_frame_end == frames);
    GRAFITE_CHECK(master_gain(first).applied == 0.04);
    GRAFITE_CHECK(control.status().frame.has_value());

    // Refresh the actual software clock immediately before arrival-based
    // submission; no hardware, sleeps or wall-clock timing assertion.
    mute.process({}, outputs, frames);
    (void)accepted(control.set_parameter(gain, 0.125));
    GRAFITE_CHECK(s.requested.at(key) == 0.125);
    const auto queued = accepted(control.parameters("voice"));
    GRAFITE_CHECK(master_gain(queued).requested == 0.125);
    GRAFITE_CHECK(master_gain(queued).applied == 0.04);
    // Values from previous calls own their storage.
    GRAFITE_CHECK(!master_gain(initial).applied && master_gain(first).requested == 0.04);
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
    SessionAppliedState applied(s, emergency, frames);
    SessionControl::Mute mute(applied, frames, frames, s.inputs, s.outputs);
    SessionControl control(s, emergency, applied, mute);
    const std::array<std::uint8_t, 3> note{0x90, 69, 100};
    const auto queues = control.queues();
    const auto& native = queue_named(queues, "keyboard");
    GRAFITE_CHECK(native.source == QueueSource::native_midi &&
                  native.native_indices == std::vector<unsigned>{7} &&
                  !native.midi_writable && native.cancel_supported);
    GRAFITE_CHECK(control.midi_access("keyboard") == E::native_midi_owned);
    rejected(control.midi("keyboard", note), E::native_midi_owned);
    GRAFITE_CHECK(accepted(control.request_cancel("keyboard")).request_id == 1);
}
void merged_ownership(const std::string& path)
{
    SessionRuntime s(path, {}, {{"keyboard", 7}, {"keyboard", 2}});
    SessionEmergency emergency(s);
    const auto frames = s.definition.processing.max_block_size;
    SessionAppliedState applied(s, emergency, frames);
    SessionControl::Mute mute(applied, frames, frames, s.inputs, s.outputs);
    SessionControl control(s, emergency, applied, mute);
    const auto queues = control.queues();
    const auto& merged = queue_named(queues, "keyboard");
    GRAFITE_CHECK(merged.source == QueueSource::merged);
    GRAFITE_CHECK(merged.native_indices == std::vector<unsigned>({2, 7}));
    GRAFITE_CHECK(merged.midi_writable && merged.cancel_supported);
}
} // namespace

int main(int argc, char** argv)
{
    GRAFITE_CHECK(argc == 2);
    exercise(argv[1]);
    native_ownership(argv[1]);
    merged_ownership(argv[1]);
}
