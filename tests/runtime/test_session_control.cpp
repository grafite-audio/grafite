// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/grafited/session_control.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <string>

namespace {
using namespace grafite;
using namespace grafite::daemon;
using E = ControlError;
const std::string generation(32, 'a');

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
    SessionControl control(s, emergency, applied, mute, generation);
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
    SessionControl control(s, emergency, applied, mute, generation);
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
    SessionControl control(s, emergency, applied, mute, generation);
    const auto queues = control.queues();
    const auto& merged = queue_named(queues, "keyboard");
    GRAFITE_CHECK(merged.source == QueueSource::merged);
    GRAFITE_CHECK(merged.native_indices == std::vector<unsigned>({2, 7}));
    GRAFITE_CHECK(merged.midi_writable && merged.cancel_supported);
}
void check_error(const AdmissionOutcome& outcome, E error)
{
    GRAFITE_CHECK(std::holds_alternative<E>(outcome));
    GRAFITE_CHECK(std::get<E>(outcome) == error);
}

void admission(const std::string& path)
{
    SessionRuntime s(path);
    SessionEmergency emergency(s);
    const auto frames = s.definition.processing.max_block_size;
    SessionAppliedState applied(s, emergency, frames);
    SessionControl::Mute mute(applied, frames, frames, s.inputs, s.outputs);
    SessionControl control(s, emergency, applied, mute, generation);
    const auto caps = control.admission_capabilities();
    GRAFITE_CHECK(caps.generation == generation && caps.clock_epoch == 1);
    GRAFITE_CHECK(caps.lead_frames == 3 * frames && caps.horizon_frames == 96000);
    const auto epoch = caps.clock_epoch;
    const io::HostTime now = 1000000000;
    const ScalarAddress gain{"voice", "parameters", "master_gain"};
    const session::ParameterAddress key{"voice", "parameters", "master_gain"};
    const auto command = [&](double value, std::optional<std::uint64_t> frame) {
        return CommandEnvelope{generation, ParameterCommand{gain, value, {epoch, frame}}};
    };
    const auto note = [&](std::optional<std::uint64_t> frame) {
        return CommandEnvelope{generation,
            MidiCommand{"keyboard", {0x90, 69, 100}, 3, {epoch, frame}}};
    };
    const auto submit = [&](const CommandEnvelope& cmd) { return control.admit(cmd, now); };
    check_error(submit(command(0.125, std::nullopt)), E::clock_unavailable);
    auto stale = command(0.125, std::nullopt);
    stale.generation = std::string(32, 'b');
    check_error(submit(stale), E::stale_generation);
    stale.generation = generation;
    std::get<ParameterCommand>(stale.command).schedule.clock_epoch = epoch + 1;
    check_error(submit(stale), E::stale_clock_epoch);
    check_error(submit({std::string(32, 'b'), MuteCommand{true}}), E::stale_generation);
    GRAFITE_CHECK(!control.status().mute.pending());
    GRAFITE_CHECK(s.requested.at(key) == 0.04);

    AudioBuffer audio(2, frames);
    std::array<AudioBufferView, 1> outputs{audio.view()};
    mute.begin_render_batch(now);
    mute.process({}, outputs, frames);
    mute.end_render_batch();
    const auto anchor = s.host().clock().snapshot();
    GRAFITE_CHECK(anchor && anchor->frame == 0 && anchor->host_time == now);

    const auto min = caps.lead_frames, max = caps.horizon_frames;
    check_error(submit(command(0.125, min - 1)), E::schedule_too_early);
    check_error(submit(command(0.125, max + 1)), E::schedule_beyond_horizon);
    check_error(submit(command(5.0, min)), E::parameter_out_of_range);
    GRAFITE_CHECK(s.requested.at(key) == 0.04);
    check_error(control.admit(command(0.125, min), now + 1000000001),
                E::timestamp_out_of_range);

    const auto first = std::get<TimedReceipt>(submit(command(0.125, min + frames)));
    GRAFITE_CHECK(first.clock_epoch == epoch && first.scheduled_frame == min + frames &&
                  first.adjustment_frames == 0);
    check_error(submit(command(0.25, min)), E::out_of_order);
    GRAFITE_CHECK(s.requested.at(key) == 0.125);
    const auto corrected = std::get<TimedReceipt>(submit(command(0.25, std::nullopt)));
    GRAFITE_CHECK(corrected.scheduled_frame == first.scheduled_frame &&
                  corrected.adjustment_frames == frames);
    const auto before = accepted(control.parameters("voice"));
    GRAFITE_CHECK(master_gain(before).applied == 0.04 &&
                  master_gain(before).requested == 0.25);

    const auto queued = std::get<TimedReceipt>(submit(note(max)));
    GRAFITE_CHECK(queued.scheduled_frame == max && queued.adjustment_frames == 0);
    check_error(submit(note(min)), E::out_of_order);
    auto invalid = note(max);
    std::get<MidiCommand>(invalid.command).bytes[2] = 128;
    check_error(submit(invalid), E::invalid_midi);
    auto& midi_queue = *s.built.runtime.event_queues.at("keyboard");
    GRAFITE_CHECK(midi_queue.producer_watermark() == max);
    for (std::size_t i = 1; i < midi_queue.capacity(); ++i)
        GRAFITE_CHECK(std::holds_alternative<TimedReceipt>(submit(note(max))));
    check_error(submit(note(max)), E::queue_full);
    GRAFITE_CHECK(midi_queue.producer_watermark() == max);
    const auto cancellation = std::get<OperationReceipt>(
        submit({generation, CancelCommand{"keyboard"}}));

    for (unsigned i = 1; i <= 5; ++i) {
        mute.begin_render_batch(now + static_cast<io::HostTime>(
            i * frames * 1000000000ULL / 48000));
        mute.process({}, outputs, frames);
        mute.end_render_batch();
    }
    GRAFITE_CHECK(midi_queue.producer_watermark() == max);
    const auto cancelled = accepted(control.cancel_state("keyboard"));
    GRAFITE_CHECK(cancelled.completed_id == cancellation.request_id &&
                  cancelled.discarded_events == midi_queue.capacity());
    const auto after = accepted(control.parameters("voice"));
    GRAFITE_CHECK(master_gain(after).applied == 0.25);
    GRAFITE_CHECK(master_gain(before).applied == 0.04);

    constexpr auto limit = std::numeric_limits<std::uint64_t>::max();
    rejected(plan_schedule(limit - 1, 1, 2, {epoch, std::nullopt}, {}),
             E::timestamp_out_of_range);
    rejected(plan_schedule(100, 3, 10, {epoch, std::nullopt}, 111),
             E::schedule_beyond_horizon);
    const auto edge = accepted(plan_schedule(100, 3, 10, {epoch, 110}, {}));
    GRAFITE_CHECK(edge.scheduled_frame == 110 && edge.adjustment_frames == 0);
}
} // namespace

int main(int argc, char** argv)
{
    GRAFITE_CHECK(argc == 2);
    exercise(argv[1]);
    native_ownership(argv[1]);
    merged_ownership(argv[1]);
    admission(argv[1]);
}
