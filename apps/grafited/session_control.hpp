// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>

#include "session_control_types.hpp"
#include "command_ledger.hpp"
#include "session_runtime.hpp"
#include "session_applied_state.hpp"
#include "session_emergency.hpp"
#include "../common/service/output_mute.hpp"

namespace grafite::daemon {

struct QueuedEvent {
    std::uint64_t adjustment_frames;
};

struct EmergencyState {
    std::uint64_t request_id, completed_id, batches, discarded_events;
    bool pending() const noexcept { return request_id != completed_id; }
};

// Pure scheduling policy; estimate is not a receiver execution guarantee.
[[nodiscard]] inline ControlResult<TimedReceipt> plan_schedule(
    std::uint64_t estimate, std::uint64_t lead, std::uint64_t horizon,
    const Schedule& schedule, std::optional<std::uint64_t> watermark)
{
    constexpr auto max = std::numeric_limits<std::uint64_t>::max();
    if (lead > horizon || horizon > max - estimate)
        return ControlError::timestamp_out_of_range;
    const auto earliest = estimate + lead;
    const auto latest = estimate + horizon;
    if (schedule.frame) {
        const auto frame = *schedule.frame;
        if (frame < earliest) return ControlError::schedule_too_early;
        if (frame > latest) return ControlError::schedule_beyond_horizon;
        if (watermark && frame < *watermark) return ControlError::out_of_order;
        return TimedReceipt{schedule.clock_epoch, frame, 0};
    }
    const auto frame = watermark ? std::max(earliest, *watermark) : earliest;
    if (frame > latest) return ControlError::schedule_beyond_horizon;
    return TimedReceipt{schedule.clock_epoch, frame, frame - earliest};
}

/// Non-owning, single control-owner facade over a fixed prepared session.
/// All dependencies outlive the facade. No processing-side calls, locks,
/// extra producers or direct reads of mutable DSP state. Not thread-safe.
class SessionControl {
public:
    using Mute = app::service::OutputMute;

    SessionControl(SessionRuntime& session, SessionEmergency& emergency,
                   SessionAppliedState& applied, Mute& mute,
                   std::string generation)
        : session_(session), emergency_(emergency), applied_(applied),
          mute_(mute), generation_(std::move(generation))
    {
        if (generation_.size() != 32 ||
            !std::all_of(generation_.begin(), generation_.end(), [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            }))
            throw std::invalid_argument("Invalid run generation");
    }

    SessionControl(const SessionControl&) = delete;
    SessionControl& operator=(const SessionControl&) = delete;

    [[nodiscard]] AdmissionCapabilities admission_capabilities() const
    {
        return {generation_, clock_epoch, lead_frames(), horizon_frames()};
    }

    [[nodiscard]] static constexpr RetryLimits retry_limits() noexcept
    { return CommandLedger::limits; }

    [[nodiscard]] ControlResult<StreamRegistration> open_stream(
        std::string_view generation)
    { return open_stream(generation, io::monotonic_now()); }

    [[nodiscard]] ControlResult<StreamRegistration> open_stream(
        std::string_view generation, io::HostTime now)
    {
        if (generation != generation_) return ControlError::stale_generation;
        return ledger_.open(now);
    }

    [[nodiscard]] ControlResult<bool> close_stream(
        std::string_view generation, std::uint64_t id)
    { return close_stream(generation, id, io::monotonic_now()); }

    [[nodiscard]] ControlResult<bool> close_stream(
        std::string_view generation, std::uint64_t id, io::HostTime now)
    {
        if (generation != generation_) return ControlError::stale_generation;
        return ledger_.close(id, now);
    }

    [[nodiscard]] ControlResult<SequencedReceipt> submit_sequenced(
        const SequencedCommand& command)
    { return submit_sequenced(command, io::monotonic_now()); }

    [[nodiscard]] ControlResult<SequencedReceipt> submit_sequenced(
        const SequencedCommand& command, io::HostTime now)
    {
        if (command.envelope.generation != generation_)
            return ControlError::stale_generation;
        return ledger_.submit(command.stream_id, command.sequence,
            command.envelope.command, now,
            [&] { return admit(command.envelope, now); });
    }

    // Unsequenced internal primitive for direct domain validation;
    // every generic wire command enters through submit_sequenced.
    [[nodiscard]] AdmissionOutcome admit(const CommandEnvelope& envelope)
    {
        return admit(envelope, io::monotonic_now());
    }

    // Explicit owner-side time for deterministic tests; never client time.
    [[nodiscard]] AdmissionOutcome admit(const CommandEnvelope& envelope,
                                         io::HostTime now)
    {
        if (envelope.generation != generation_) return ControlError::stale_generation;
        return std::visit([&](const auto& command) {
            return admit_one(command, now);
        }, envelope.command);
    }

    [[nodiscard]] ControlStatus status()
    {
        const auto gate = mute_.state();
        const auto anchor = session_.host().clock().snapshot();
        return {session_.definition.processing.sample_rate,
                session_.definition.processing.max_block_size,
                session_.host().graph_count(),
                {gate.request_id, gate.completed_id, gate.requested_muted,
                 gate.completed_muted},
                anchor ? std::optional<std::uint64_t>{anchor->frame}
                       : std::nullopt};
    }

    [[nodiscard]] SessionDescriptor describe_session() const
    {
        const auto& d = session_.definition;
        return {d.identity.id, d.identity.label, d.schema_version,
                describe_buses(d.audio_inputs, session_.inputs),
                describe_buses(d.audio_outputs, session_.outputs)};
    }

    [[nodiscard]] SessionIdentity session_identity(ReadWindow w) const
    {
        const auto& d = session_.definition;
        const bool omit = d.identity.label.size() > w.metadata_bytes;
        return {d.identity.id, omit ? std::string{} : d.identity.label,
                d.schema_version, omit};
    }

    [[nodiscard]] ResourcePage<DirectedBusDescriptor> bus_page(ReadWindow w) const
    {
        const auto& d = session_.definition;
        ResourcePage<DirectedBusDescriptor> result;
        result.total = d.audio_inputs.size() + d.audio_outputs.size();
        const auto add = [&](const auto& bindings, const auto& widths,
                             bool input, std::size_t base) {
            for (std::size_t i = 0; i < bindings.size(); ++i) {
                if (base + i < w.offset || result.items.size() >= w.limit) continue;
                result.items.push_back({describe_bus(bindings[i], widths.at(i)), input});
            }
        };
        add(d.audio_inputs, session_.inputs, true, 0);
        add(d.audio_outputs, session_.outputs, false, d.audio_inputs.size());
        return result;
    }

    [[nodiscard]] std::vector<GraphDescriptor> graphs() const
    { return graph_page({}).items; }

    [[nodiscard]] ResourcePage<GraphDescriptor> graph_page(ReadWindow w) const
    {
        ResourcePage<GraphDescriptor> result;
        const auto& graphs = session_.definition.graphs;
        result.total = graphs.size();
        for (std::size_t i = std::min(w.offset, result.total);
             i < result.total && result.items.size() < w.limit; ++i) {
            const auto& g = graphs[i];
            const bool omit = g.identity.label.size() > w.metadata_bytes;
            result.items.push_back({g.identity.id,
                omit ? std::string{} : g.identity.label, omit});
        }
        return result;
    }

    [[nodiscard]] ControlResult<std::vector<ModuleDescriptor>> modules(
        const std::string& graph) const
    {
        auto result = module_page(graph, {});
        if (const auto* e = std::get_if<ControlError>(&result)) return *e;
        return std::move(std::get<ResourcePage<ModuleDescriptor>>(result).items);
    }

    [[nodiscard]] ControlResult<ResourcePage<ModuleDescriptor>> module_page(
        const std::string& graph, ReadWindow w) const
    {
        const auto group = emergency_.modules.find(graph);
        if (group == emergency_.modules.end()) return ControlError::unknown_graph;
        ResourcePage<ModuleDescriptor> result;
        result.total = group->second.size();
        std::size_t i = 0;
        for (const auto& [id, slot] : group->second) {
            if (i++ < w.offset) continue;
            if (result.items.size() == w.limit) break;
            result.items.push_back({id, slot->supported()});
        }
        return result;
    }

    [[nodiscard]] std::vector<QueueDescriptor> queues() const
    { return queue_page({}).items; }

    [[nodiscard]] ResourcePage<QueueDescriptor> queue_page(ReadWindow w) const
    {
        ResourcePage<QueueDescriptor> result;
        const auto& queues = session_.definition.event_inputs;
        result.total = queues.size();
        for (std::size_t i = std::min(w.offset, result.total);
             i < result.total && result.items.size() < w.limit; ++i) {
            const auto& q = queues[i];
            const auto caps = session_.built.resolved.event_input_capabilities(q.input);
            const auto kind = caps.midi
                ? (caps.parameter ? QueueKind::mixed : QueueKind::raw_midi)
                : (caps.parameter ? QueueKind::parameter : QueueKind::unclassified);
            auto source = caps.midi || caps.parameter
                ? QueueSource::service : QueueSource::none;
            std::vector<unsigned> indices;
            const auto native = session_.native_bindings.find(q.identity.id);
            if (native != session_.native_bindings.end()) {
                source = QueueSource::native_midi;
                indices.push_back(native->second);
            } else if (session_.merged_bindings.count(q.identity.id)) {
                source = QueueSource::merged;
                indices = session_.merged_indices(q.identity.id);
            }
            result.items.push_back({q.identity.id, q.input.graph, q.input.port,
                              q.capacity, kind, caps.midi, caps.parameter,
                              source, std::move(indices),
                              session_.midi.count(q.identity.id) != 0,
                              emergency_.queues.at(q.identity.id)->supported()});
        }
        return result;
    }

    [[nodiscard]] ControlResult<GraphParameters> parameters(
        const std::string& graph, ReadWindow w = {})
    {
        if (!session_.built.runtime.bindings.graphs.count(graph))
            return ControlError::unknown_graph;
        // Consume once; own every returned value before the next read.
        // Requested values are control-side state, not part of this snapshot.
        const auto& snapshot = applied_.read();
        GraphParameters result{snapshot.sequence,
            snapshot.sequence ? std::optional<std::uint64_t>{snapshot.frame_end}
                              : std::nullopt, {}};
        for (const auto& [address, d] : session_.built.resolved.parameters) {
            if (std::get<0>(address) != graph) continue;
            if (result.total++ < w.offset || result.parameters.size() >= w.limit)
                continue;
            const bool omit_label = d.label.size() > w.metadata_bytes;
            const bool omit_unit = d.unit.size() > w.metadata_bytes;
            result.parameters.push_back({
                std::get<1>(address), d.key,
                omit_label ? std::string{} : d.label,
                omit_unit ? std::string{} : d.unit,
                d.minimum, d.maximum, d.default_value,
                session_.requested.at(address),
                session_.built.resolved.parameter_queue(address) != nullptr,
                applied_.value(snapshot, address), omit_label, omit_unit});
            auto& choices = result.parameters.back().choices;
            choices.reserve(d.choices.size());
            for (const auto& choice : d.choices)
                choices.push_back({choice.value, choice.key});
        }
        return result;
    }

    [[nodiscard]] ControlResult<QueuedEvent> set_parameter(
        const ScalarAddress& address, double value)
    {
        FrameIndex adjustment = 0;
        const auto result = session_.set_parameter(
            {address.graph, address.input, address.key}, value, adjustment);
        return parameter_result(result, adjustment);
    }

    // Internal ownership check shared by arrival and strict admission.
    // Wire mutations always enter through submit_sequenced.
    [[nodiscard]] std::optional<ControlError> midi_access(
        const std::string& queue) const
    {
        if (session_.native_bindings.count(queue))
            return ControlError::native_midi_owned;
        if (!session_.midi.count(queue))
            return ControlError::unknown_or_non_midi_queue;
        return std::nullopt;
    }

    [[nodiscard]] ControlResult<QueuedEvent> midi(
        const std::string& queue, std::span<const std::uint8_t> bytes)
    {
        if (const auto error = midi_access(queue)) return *error;
        FrameIndex adjustment = 0;
        const auto result = session_.midi.at(queue)->submit_arrival(
            io::monotonic_now(), bytes, adjustment);
        return midi_result(result, adjustment);
    }

    [[nodiscard]] ControlResult<OperationReceipt> request_mute(bool muted)
    {
        const auto id = mute_.request(muted);
        if (!id) return ControlError::mute_id_exhausted;
        return OperationReceipt{*id};
    }

    [[nodiscard]] ControlResult<OperationReceipt> request_panic(
        const std::string& graph, const std::string& module)
    { return request(module_slot(graph, module)); }

    [[nodiscard]] ControlResult<EmergencyState> panic_state(
        const std::string& graph, const std::string& module)
    { return state(module_slot(graph, module)); }

    [[nodiscard]] ControlResult<OperationReceipt> request_cancel(
        const std::string& queue)
    { return request(queue_slot(queue)); }

    [[nodiscard]] ControlResult<EmergencyState> cancel_state(
        const std::string& queue)
    { return state(queue_slot(queue)); }

private:
    static constexpr std::uint64_t clock_epoch = 1;

    std::uint64_t lead_frames() const noexcept
    { return 3 * static_cast<std::uint64_t>(session_.definition.processing.max_block_size); }

    std::uint64_t horizon_frames() const noexcept
    {
        return static_cast<std::uint64_t>(
            std::ceil(2.0 * session_.definition.processing.sample_rate));
    }

    ControlResult<TimedReceipt> plan(const Schedule& schedule,
                                     const event::ScheduledEventQueue& queue,
                                     io::HostTime now)
    {
        if (schedule.clock_epoch != clock_epoch) return ControlError::stale_clock_epoch;
        const auto& clock = session_.host().clock();
        const auto anchor = clock.snapshot();
        if (!anchor) return ControlError::clock_unavailable;
        const auto estimate = clock.map(*anchor, now, 0);
        if (!estimate) return ControlError::timestamp_out_of_range;
        return plan_schedule(*estimate, lead_frames(), horizon_frames(),
                             schedule, queue.producer_watermark());
    }

    AdmissionOutcome admit_one(const ParameterCommand& command, io::HostTime now)
    {
        if (command.schedule.clock_epoch != clock_epoch)
            return ControlError::stale_clock_epoch;
        const session::ParameterAddress address{
            command.address.graph, command.address.input, command.address.key};
        const auto found = session_.built.resolved.parameters.find(address);
        const auto* queue = session_.built.resolved.parameter_queue(address);
        if (found == session_.built.resolved.parameters.end() || !queue)
            return ControlError::unknown_parameter;
        if (!found->second.accepts(command.value))
            return ControlError::parameter_out_of_range;
        const auto planned = plan(command.schedule,
            *session_.built.runtime.event_queues.at(queue->name), now);
        if (const auto* error = std::get_if<ControlError>(&planned)) return *error;
        const auto receipt = std::get<TimedReceipt>(planned);
        const auto result = session_.set_parameter_frame(
            address, command.value, receipt.scheduled_frame);
        return admission_result(parameter_result(result, 0), receipt);
    }

    AdmissionOutcome admit_one(const MidiCommand& command, io::HostTime now)
    {
        if (command.schedule.clock_epoch != clock_epoch)
            return ControlError::stale_clock_epoch;
        if (const auto error = midi_access(command.queue)) return *error;
        if (!command.size || command.size > command.bytes.size())
            return ControlError::invalid_midi;
        const auto planned = plan(command.schedule,
            *session_.built.runtime.event_queues.at(command.queue), now);
        if (const auto* error = std::get_if<ControlError>(&planned)) return *error;
        const auto receipt = std::get<TimedReceipt>(planned);
        const auto result = session_.midi.at(command.queue)->submit_frame(
            receipt.scheduled_frame,
            std::span<const std::uint8_t>(command.bytes.data(), command.size));
        return admission_result(midi_result(result, 0), receipt);
    }

    AdmissionOutcome admit_one(const MuteCommand& command, io::HostTime)
    { return operation_result(request_mute(command.muted)); }

    AdmissionOutcome admit_one(const PanicCommand& command, io::HostTime)
    { return operation_result(request_panic(command.graph, command.module)); }

    AdmissionOutcome admit_one(const CancelCommand& command, io::HostTime)
    { return operation_result(request_cancel(command.queue)); }

    static ControlResult<QueuedEvent> parameter_result(
        io::ParameterSubmitResult result, FrameIndex adjustment)
    {
        using R = io::ParameterSubmitResult;
        switch (result) {
        case R::accepted: return QueuedEvent{adjustment};
        case R::unknown_id: return ControlError::unknown_parameter;
        case R::out_of_range: return ControlError::parameter_out_of_range;
        case R::full: return ControlError::queue_full;
        case R::out_of_order: return ControlError::out_of_order;
        case R::clock_unavailable: return ControlError::clock_unavailable;
        case R::timestamp_out_of_range:
            return ControlError::timestamp_out_of_range;
        }
        throw std::logic_error("Unknown parameter submission result");
    }

    static ControlResult<QueuedEvent> midi_result(
        io::MidiSubmitResult result, FrameIndex adjustment)
    {
        using R = io::MidiSubmitResult;
        switch (result) {
        case R::accepted: return QueuedEvent{adjustment};
        case R::invalid_message: return ControlError::invalid_midi;
        case R::full: return ControlError::queue_full;
        case R::out_of_order: return ControlError::out_of_order;
        case R::clock_unavailable: return ControlError::clock_unavailable;
        case R::timestamp_out_of_range:
            return ControlError::timestamp_out_of_range;
        }
        throw std::logic_error("Unknown MIDI submission result");
    }

    static AdmissionOutcome admission_result(const ControlResult<QueuedEvent>& result,
                                             TimedReceipt receipt)
    {
        if (const auto* error = std::get_if<ControlError>(&result)) return *error;
        return receipt;
    }

    static AdmissionOutcome operation_result(const ControlResult<OperationReceipt>& result)
    {
        if (const auto* error = std::get_if<ControlError>(&result)) return *error;
        return std::get<OperationReceipt>(result);
    }

    static BusDescriptor describe_bus(const session::AudioBinding& b,
                                      ChannelCount width)
    { return {b.identity.id, b.endpoint.graph, b.endpoint.port, width}; }

    static std::vector<BusDescriptor> describe_buses(
        const std::vector<session::AudioBinding>& bindings,
        const std::vector<ChannelCount>& widths)
    {
        std::vector<BusDescriptor> result;
        result.reserve(bindings.size());
        for (std::size_t i = 0; i < bindings.size(); ++i) {
            const auto& b = bindings[i];
            result.push_back(describe_bus(b, widths.at(i)));
        }
        return result;
    }

    // Borrowed slots never cross the facade boundary.
    using SlotResult = ControlResult<SessionEmergency::Slot*>;

    SlotResult module_slot(const std::string& graph, const std::string& module)
    {
        const auto group = emergency_.modules.find(graph);
        if (group == emergency_.modules.end()) return ControlError::unknown_graph;
        const auto found = group->second.find(module);
        if (found == group->second.end()) return ControlError::unknown_module;
        return checked_slot(*found->second);
    }

    SlotResult queue_slot(const std::string& queue)
    {
        const auto found = emergency_.queues.find(queue);
        if (found == emergency_.queues.end()) return ControlError::unknown_queue;
        return checked_slot(*found->second);
    }

    static SlotResult checked_slot(SessionEmergency::Slot& slot)
    {
        if (!slot.supported()) return ControlError::emergency_unsupported;
        return &slot;
    }

    ControlResult<OperationReceipt> request(SlotResult target)
    {
        if (const auto* error = std::get_if<ControlError>(&target)) return *error;
        const auto id = emergency_.request(*std::get<SessionEmergency::Slot*>(target));
        if (!id) return ControlError::emergency_id_exhausted;
        return OperationReceipt{*id};
    }

    static ControlResult<EmergencyState> state(SlotResult target)
    {
        if (const auto* error = std::get_if<ControlError>(&target)) return *error;
        const auto value = std::get<SessionEmergency::Slot*>(target)->state();
        return EmergencyState{value.request_id, value.completion.completed_id,
                              value.completion.batches,
                              value.completion.discarded_events};
    }

    SessionRuntime& session_;
    SessionEmergency& emergency_;
    SessionAppliedState& applied_;
    Mute& mute_;
    const std::string generation_;
    CommandLedger ledger_;
};

} // namespace grafite::daemon
