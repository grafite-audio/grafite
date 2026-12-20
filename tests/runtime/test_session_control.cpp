// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/grafited/session_control.hpp"
#include "../../apps/grafited/session_v2_reads.hpp"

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

void bounded_pages()
{
    using namespace grafite::daemon::v2;
    using grafite::detail::json::Json;
    using grafite::detail::json::Number;
    using grafite::detail::json::Parser;
    // Control characters expand to six bytes each in the JSON string.
    // The byte budget, not the item limit, must shorten this page.
    ResourcePage<GraphDescriptor> graphs;
    graphs.total = 32;
    for (std::size_t i = 0; i < graphs.total; ++i)
        graphs.items.push_back({"graph_" + std::to_string(i),
                                std::string(metadata_budget, '\x01')});
    const auto response = page(generation, {0, 64, metadata_budget}, graphs);
    GRAFITE_CHECK(response.code == 200 && response.body.size() <= response_budget);
    const auto parsed = Parser<ReadError>(response.body,
        {response_budget, metadata_budget, 512, 8, 128}).parse();
    const auto& object = std::get<Json::Object>(parsed.data);
    const auto& items = std::get<Json::Array>(object.at("items").data);
    GRAFITE_CHECK(!items.empty() && items.size() < graphs.total);
    GRAFITE_CHECK(std::get<Number>(object.at("next_offset").data).text ==
                  std::to_string(items.size()));
    const auto& first = std::get<Json::Object>(items.front().data);
    GRAFITE_CHECK(std::get<std::string>(first.at("label").data) ==
                  graphs.items.front().label);
    BoundedJson output(8);
    output.out << "12345678";
    bool rejected = false;
    try { output.out << '9'; }
    catch (const ResponseLimit&) { rejected = true; }
    GRAFITE_CHECK(rejected && output.data().size() == 8);
}

void discrete_metadata()
{
    using namespace grafite::daemon::v2;
    using grafite::detail::json::Json;
    ScalarDescriptor scalar{"control", "mode", "Mode", "", -2, 5, 0, 5,
                            true, 0, false, false,
                            {{-2, "negative"}, {0, "off"}, {5, "high"}}};
    BoundedJson output(item_budget);
    item(output.out, scalar);
    const auto parsed = grafite::detail::json::Parser<ReadError>(
        output.data(), {item_budget, metadata_budget, 512, 8, 128}).parse();
    const auto& object = std::get<Json::Object>(parsed.data);
    const auto& choices = std::get<Json::Array>(object.at("choices").data);
    GRAFITE_CHECK(choices.size() == 3);
    const auto& first = std::get<Json::Object>(choices[0].data);
    GRAFITE_CHECK(std::get<std::string>(first.at("key").data) == "negative");
    GRAFITE_CHECK(std::get<grafite::detail::json::Number>(
                      first.at("value").data).text == "-2");
    // Maximal bounded choice metadata must fit even alongside escaped
    // labels/units and maximum-sized symbolic input/parameter keys.
    auto large = scalar;
    large.input = std::string(128, 'i');
    large.key = std::string(128, 'k');
    large.label = large.unit = std::string(metadata_budget, '\x01');
    large.choices.clear();
    for (std::int32_t i = 0; i < 32; ++i)
        large.choices.push_back({i, std::string(60, 'a') + std::to_string(i)});
    large.minimum = 0;
    large.maximum = 31;
    BoundedJson bounded(item_budget);
    item(bounded.out, large);
    GRAFITE_CHECK(bounded.data().size() <= item_budget);

    scalar.choices.clear();
    BoundedJson legacy(item_budget);
    item(legacy.out, scalar);
    GRAFITE_CHECK(legacy.data().find("\"choices\"") == std::string::npos);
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
    const auto page1 = control.graph_page({0, 1, 0});
    GRAFITE_CHECK(page1.total == 1 && page1.items.size() == 1);
    GRAFITE_CHECK(page1.items.front().id == graphs.front().id);
    GRAFITE_CHECK(control.graph_page({1, 1, 0}).items.empty());
    const auto bus_page = control.bus_page({0, 1, 0});
    GRAFITE_CHECK(bus_page.total == 1 && bus_page.items.size() == 1 &&
                  !bus_page.items.front().input);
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
    const auto first_page = accepted(control.parameters("voice", {0, 1, 0}));
    GRAFITE_CHECK(first_page.total == initial.parameters.size() &&
                  first_page.parameters.size() == 1 &&
                  first_page.applied_sequence == 0 &&
                  !first_page.parameters.front().applied);
    const auto empty_page = accepted(control.parameters(
        "voice", {initial.parameters.size(), 1, 0}));
    GRAFITE_CHECK(empty_page.total == initial.parameters.size() &&
                  empty_page.parameters.empty());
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

void dynamic_oscillator_admission(const std::string& path)
{
    SessionRuntime s(path);
    SessionEmergency emergency(s);
    const auto frames = s.definition.processing.max_block_size;
    SessionAppliedState applied(s, emergency, frames);
    SessionControl::Mute mute(applied, frames, frames, s.inputs, s.outputs);
    SessionControl control(s, emergency, applied, mute, generation);
    const ScalarAddress wave{"processor", "parameters", "waveform"};
    const auto caps = control.admission_capabilities();
    const auto snapshot = [&] {
        const auto state = accepted(control.parameters("processor"));
        GRAFITE_CHECK(state.parameters.size() == 1);
        return state.parameters.front();
    };
    auto initial = snapshot();
    GRAFITE_CHECK(initial.choices.size() == 8 && initial.default_value == 0 &&
                  initial.requested == 2 && !initial.applied);
    GRAFITE_CHECK(initial.choices[5].value == 5 &&
                  initial.choices[5].key == "wide_pulse");
    rejected(control.set_parameter(wave, 2.5), E::parameter_out_of_range);
    const io::HostTime now = 1000000000;
    AudioBuffer frequency(1, frames), audio(1, frames);
    for (FrameCount i = 0; i < frames; ++i) frequency.view()(0, i) = 440;
    const std::array<ConstAudioBufferView, 1> in{frequency.view()};
    std::array<AudioBufferView, 1> out{audio.view()};
    const auto render = [&](unsigned block) {
        mute.begin_render_batch(now + static_cast<io::HostTime>(
            block * frames * 1000000000ULL / 48000));
        mute.process(in, out, frames);
        mute.end_render_batch();
    };
    render(0);
    GRAFITE_CHECK(snapshot().applied == 2);
    const auto command = [&](double value) {
        return CommandEnvelope{generation,
            ParameterCommand{wave, value, {caps.clock_epoch, caps.lead_frames}}};
    };
    check_error(control.admit(command(2.5), now), E::parameter_out_of_range);
    check_error(control.admit(command(8), now), E::parameter_out_of_range);
    GRAFITE_CHECK(snapshot().requested == 2);
    const auto queued = std::get<TimedReceipt>(control.admit(command(5), now));
    GRAFITE_CHECK(queued.scheduled_frame == caps.lead_frames);
    GRAFITE_CHECK(snapshot().requested == 5 && snapshot().applied == 2);
    for (unsigned i = 1; i <= 4; ++i) render(i);
    const auto after = snapshot();
    GRAFITE_CHECK(after.requested == 5 && after.applied == 5);
    GRAFITE_CHECK(std::isfinite(audio.view()(0, 0)));
}

void noise_admission(const std::string& path)
{
    SessionRuntime s(path);
    SessionEmergency emergency(s);
    const auto frames = s.definition.processing.max_block_size;
    SessionAppliedState applied(s, emergency, frames);
    SessionControl::Mute mute(applied, frames, frames, s.inputs, s.outputs);
    SessionControl control(s, emergency, applied, mute, generation);
    const ScalarAddress color{"processor", "parameters", "color"};
    const auto caps = control.admission_capabilities();
    const auto snapshot = [&] {
        const auto state = accepted(control.parameters("processor"));
        GRAFITE_CHECK(state.parameters.size() == 1);
        return state.parameters.front();
    };
    const auto initial = snapshot();
    GRAFITE_CHECK(initial.choices.size() == 2 && initial.default_value == 0 &&
                  initial.requested == 1 && !initial.applied);
    GRAFITE_CHECK(initial.choices[1].value == 1 && initial.choices[1].key == "pink");
    rejected(control.set_parameter(color, 0.5), E::parameter_out_of_range);
    const io::HostTime now = 1000000000;
    AudioBuffer audio(1, frames);
    std::array<AudioBufferView, 1> out{audio.view()};
    const auto render = [&](unsigned block) {
        mute.begin_render_batch(now + static_cast<io::HostTime>(
            block * frames * 1000000000ULL / 48000));
        mute.process({}, out, frames);
        mute.end_render_batch();
    };
    render(0);
    GRAFITE_CHECK(snapshot().applied == 1);
    const auto command = [&](double value) {
        return CommandEnvelope{generation,
            ParameterCommand{color, value, {caps.clock_epoch, caps.lead_frames}}};
    };
    check_error(control.admit(command(0.5), now), E::parameter_out_of_range);
    check_error(control.admit(command(2), now), E::parameter_out_of_range);
    GRAFITE_CHECK(snapshot().requested == 1);
    const auto queued = std::get<TimedReceipt>(control.admit(command(0), now));
    GRAFITE_CHECK(queued.scheduled_frame == caps.lead_frames);
    GRAFITE_CHECK(snapshot().requested == 0 && snapshot().applied == 1);
    for (unsigned i = 1; i <= 4; ++i) render(i);
    GRAFITE_CHECK(snapshot().applied == 0);
    bool nonzero = false;
    for (FrameCount i = 0; i < frames; ++i) {
        const auto v = audio.view()(0, i);
        GRAFITE_CHECK(std::isfinite(v) && std::abs(v) <= 1);
        nonzero |= v != 0;
    }
    GRAFITE_CHECK(nonzero);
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
void ledger_policy()
{
    CommandLedger ledger;
    constexpr std::int64_t now = 1000000000;
    constexpr auto timeout = static_cast<std::int64_t>(
        CommandLedger::limits.idle_timeout_ns);
    const auto id = accepted(ledger.open(now)).stream_id;
    const auto second = accepted(ledger.open(now)).stream_id;
    GRAFITE_CHECK(id == 1 && second == 2);
    unsigned calls = 0;
    const auto invoke = [&]() -> AdmissionOutcome {
        ++calls;
        return OperationReceipt{calls};
    };
    const Command mute = MuteCommand{true};
    const auto send = [&](std::uint64_t stream, std::uint64_t seq,
                          const Command& c, std::int64_t time = 1000000000) {
        return ledger.submit(stream, seq, c, time, invoke);
    };
    rejected(send(0, 1, mute), E::unknown_stream);
    rejected(send(id, 0, mute), E::invalid_sequence);
    rejected(send(id, 2, mute), E::sequence_gap);
    rejected(send(id, 1, CancelCommand{std::string(129, 'a')}),
             E::malformed_command);
    rejected(send(id, 1, CancelCommand{"bad key"}), E::malformed_command);
    rejected(send(id, 1, ParameterCommand{{"g", "i", "p"},
        std::numeric_limits<double>::quiet_NaN(), {1, {}}}), E::malformed_command);
    rejected(send(id, 1, MidiCommand{"q", {}, 4, {1, {}}}), E::malformed_command);
    GRAFITE_CHECK(calls == 0);
    const auto original = accepted(send(id, 1, mute));
    GRAFITE_CHECK(original.stream_id == id && original.sequence == 1 &&
                  !original.replayed && std::get<OperationReceipt>(original.outcome).request_id == 1);
    const auto replay = accepted(send(id, 1, mute));
    GRAFITE_CHECK(replay.replayed && std::get<OperationReceipt>(replay.outcome).request_id == 1);
    rejected(send(id, 1, MuteCommand{false}), E::sequence_conflict);
    GRAFITE_CHECK(calls == 1);

    // Independent streams; canonical equality ignores unused MIDI bytes
    // and treats signed floating zero as one numerical value.
    Command midi = MidiCommand{"q", {0xc0, 12, 0}, 2, {1, 100}};
    (void)accepted(send(second, 1, midi));
    std::get<MidiCommand>(midi).bytes[2] = 77;
    GRAFITE_CHECK(accepted(send(second, 1, midi)).replayed);
    std::get<MidiCommand>(midi).schedule.frame = 101;
    rejected(send(second, 1, midi), E::sequence_conflict);
    Command scalar = ParameterCommand{{"g", "i", "p"}, -0.0, {1, {}}};
    (void)accepted(send(second, 2, scalar));
    std::get<ParameterCommand>(scalar).value = 0.0;
    GRAFITE_CHECK(accepted(send(second, 2, scalar)).replayed);
    GRAFITE_CHECK(calls == 3);

    for (std::uint64_t n = 2; n <= CommandLedger::limits.retained_outcomes + 1; ++n)
        (void)accepted(send(id, n, mute));
    const auto before = calls;
    rejected(send(id, 1, mute), E::outcome_expired);
    GRAFITE_CHECK(accepted(send(id, 2, mute)).replayed);
    GRAFITE_CHECK(calls == before);
    GRAFITE_CHECK(accepted(ledger.close(second, now)));
    rejected(send(second, 1, mute), E::unknown_stream);

    // Exact expiry boundary; valid replay extends lifetime, rejected
    // conflicts/gaps do not. Expired IDs never reopen on mutation.
    GRAFITE_CHECK(accepted(send(id, 2, mute, now + timeout - 1)).replayed);
    rejected(send(id, 2, MuteCommand{false}, now + timeout), E::sequence_conflict);
    rejected(send(id, 2, mute, now + 2 * timeout - 1), E::unknown_stream);
    const auto fresh = accepted(ledger.open(now + 2 * timeout)).stream_id;
    GRAFITE_CHECK(fresh > second);
    rejected(send(fresh, 2, mute, now + 2 * timeout), E::sequence_gap);

    // An unexpected callback exception must not permit execution again.
    const auto fail = [&]() -> AdmissionOutcome {
        ++calls;
        throw std::runtime_error("injected admission failure");
    };
    const auto fault = accepted(ledger.submit(fresh, 1, mute, now + 2 * timeout, fail));
    check_error(fault.outcome, E::admission_indeterminate);
    const auto after_failure = calls;
    const auto retained = accepted(send(fresh, 1, mute, now + 2 * timeout));
    GRAFITE_CHECK(retained.replayed);
    check_error(retained.outcome, E::admission_indeterminate);
    rejected(send(fresh, 2, mute, now + 2 * timeout), E::stream_faulted);
    GRAFITE_CHECK(calls == after_failure);

    CommandLedger full;
    for (std::size_t i = 0; i < CommandLedger::limits.active_streams; ++i)
        (void)accepted(full.open(now));
    rejected(full.open(now), E::stream_limit);
    GRAFITE_CHECK(accepted(full.open(now + timeout)).stream_id ==
                  CommandLedger::limits.active_streams + 1);
    CommandLedger exhausted(std::numeric_limits<std::uint64_t>::max() - 1);
    GRAFITE_CHECK(accepted(exhausted.open(now)).stream_id ==
                  std::numeric_limits<std::uint64_t>::max());
    rejected(exhausted.open(now), E::stream_id_exhausted);
}

void sequenced_admission(const std::string& path)
{
    SessionRuntime s(path);
    SessionEmergency emergency(s);
    const auto frames = s.definition.processing.max_block_size;
    SessionAppliedState applied(s, emergency, frames);
    SessionControl::Mute mute(applied, frames, frames, s.inputs, s.outputs);
    SessionControl control(s, emergency, applied, mute, generation);
    constexpr io::HostTime now = 1000000000;
    const std::string stale(32, 'b');
    rejected(control.open_stream(stale, now), E::stale_generation);
    const auto id = accepted(control.open_stream(generation, now)).stream_id;
    const auto other = accepted(control.open_stream(generation, now)).stream_id;
    const auto epoch = control.admission_capabilities().clock_epoch;
    const auto submit = [&](std::uint64_t stream, std::uint64_t n, Command c) {
        return accepted(control.submit_sequenced(
            {stream, n, {generation, std::move(c)}}, now));
    };
    const Command note = MidiCommand{"keyboard", {0x90, 69, 100}, 3, {epoch, {}}};
    const auto no_clock = submit(id, 1, note);
    check_error(no_clock.outcome, E::clock_unavailable);

    AudioBuffer audio(2, frames);
    std::array<AudioBufferView, 1> outputs{audio.view()};
    mute.begin_render_batch(now);
    mute.process({}, outputs, frames);
    mute.end_render_batch();
    const auto replay = submit(id, 1, note);
    GRAFITE_CHECK(replay.replayed);
    check_error(replay.outcome, E::clock_unavailable);
    const auto receipt = submit(id, 2, note);
    const auto duplicate = submit(id, 2, note);
    GRAFITE_CHECK(duplicate.replayed);
    GRAFITE_CHECK(std::get<TimedReceipt>(duplicate.outcome).scheduled_frame ==
                  std::get<TimedReceipt>(receipt.outcome).scheduled_frame);
    rejected(control.submit_sequenced({id, 3, {stale, note}}, now),
             E::stale_generation);
    rejected(control.close_stream(stale, id, now), E::stale_generation);

    // Two accepted MIDI events from distinct streams, not three. A lost
    // reply and replay cannot add a second publication.
    (void)std::get<TimedReceipt>(submit(other, 1, note).outcome);
    const Command cancel = CancelCommand{"keyboard"};
    const auto op = submit(id, 3, cancel);
    GRAFITE_CHECK(submit(id, 3, cancel).replayed);
    const auto request_id = std::get<OperationReceipt>(op.outcome).request_id;
    GRAFITE_CHECK(request_id == 1);
    GRAFITE_CHECK(accepted(control.cancel_state("keyboard")).request_id == 1);
    mute.begin_render_batch(now + 10000000);
    mute.process({}, outputs, frames);
    mute.end_render_batch();
    const auto completed = accepted(control.cancel_state("keyboard"));
    GRAFITE_CHECK(completed.completed_id == request_id &&
                  completed.discarded_events == 2);
    GRAFITE_CHECK(submit(id, 3, cancel).replayed);
    GRAFITE_CHECK(accepted(control.cancel_state("keyboard")).request_id == request_id);

    // Closing a stream does not cancel the queue or remove a graph.
    (void)std::get<OperationReceipt>(submit(other, 2, MuteCommand{true}).outcome);
    GRAFITE_CHECK(accepted(control.close_stream(generation, other, now)));
    rejected(control.submit_sequenced({other, 2, {generation, MuteCommand{true}}}, now),
             E::unknown_stream);
    GRAFITE_CHECK(control.status().mute.requested_muted && control.graphs().size() == 1);
}
} // namespace

int main(int argc, char** argv)
{
    GRAFITE_CHECK(argc == 4);
    bounded_pages();
    discrete_metadata();
    dynamic_oscillator_admission(argv[2]);
    noise_admission(argv[3]);
    exercise(argv[1]);
    native_ownership(argv[1]);
    merged_ownership(argv[1]);
    admission(argv[1]);
    ledger_policy();
    sequenced_admission(argv[1]);
}
