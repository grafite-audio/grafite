// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <variant>

#include "session_control_types.hpp"
#include "session_runtime.hpp"
#include "session_applied_state.hpp"
#include "session_emergency.hpp"
#include "../common/service/output_mute.hpp"

namespace grafite::daemon {

// Internal control-side outcomes. No HTTP status or wire encoding here.
// These are not a public SDK or the versioned E3 protocol.
enum class ControlError {
    unknown_parameter, parameter_out_of_range, invalid_midi,
    queue_full, out_of_order, clock_unavailable, timestamp_out_of_range,
    native_midi_owned, unknown_or_non_midi_queue,
    unknown_graph, unknown_module, unknown_queue, emergency_unsupported,
    emergency_id_exhausted, mute_id_exhausted
};

template<class T>
using ControlResult = std::variant<T, ControlError>;

struct QueuedEvent {
    std::uint64_t adjustment_frames;
};

struct OperationReceipt {
    std::uint64_t request_id;
};

struct EmergencyState {
    std::uint64_t request_id, completed_id, batches, discarded_events;
    bool pending() const noexcept { return request_id != completed_id; }
};

// Separate symbolic control address from the core's internal parameter ID.
struct ScalarAddress {
    std::string graph, input, key;
};

/// Non-owning, single control-owner facade over a fixed prepared session.
/// All dependencies outlive the facade. No processing-side calls, locks,
/// extra producers or direct reads of mutable DSP state. Not thread-safe.
class SessionControl {
public:
    using Mute = app::service::OutputMute;

    SessionControl(SessionRuntime& session, SessionEmergency& emergency,
                   SessionAppliedState& applied, Mute& mute) noexcept
        : session_(session), emergency_(emergency), applied_(applied),
          mute_(mute) {}

    SessionControl(const SessionControl&) = delete;
    SessionControl& operator=(const SessionControl&) = delete;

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

    [[nodiscard]] std::vector<GraphDescriptor> graphs() const
    {
        std::vector<GraphDescriptor> result;
        result.reserve(session_.definition.graphs.size());
        for (const auto& g : session_.definition.graphs)
            result.push_back({g.identity.id, g.identity.label});
        return result;
    }

    [[nodiscard]] ControlResult<std::vector<ModuleDescriptor>> modules(
        const std::string& graph) const
    {
        const auto group = emergency_.modules.find(graph);
        if (group == emergency_.modules.end()) return ControlError::unknown_graph;
        std::vector<ModuleDescriptor> result;
        result.reserve(group->second.size());
        for (const auto& [id, slot] : group->second)
            result.push_back({id, slot->supported()});
        return result;
    }

    [[nodiscard]] std::vector<QueueDescriptor> queues() const
    {
        std::vector<QueueDescriptor> result;
        result.reserve(session_.definition.event_inputs.size());
        for (const auto& q : session_.definition.event_inputs) {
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
            result.push_back({q.identity.id, q.input.graph, q.input.port,
                              q.capacity, kind, caps.midi, caps.parameter,
                              source, std::move(indices),
                              session_.midi.count(q.identity.id) != 0,
                              emergency_.queues.at(q.identity.id)->supported()});
        }
        return result;
    }

    [[nodiscard]] ControlResult<GraphParameters> parameters(
        const std::string& graph)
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
            result.parameters.push_back({
                std::get<1>(address), d.key, d.label, d.unit,
                d.minimum, d.maximum, d.default_value,
                session_.requested.at(address),
                session_.built.resolved.parameter_queue(address) != nullptr,
                applied_.value(snapshot, address)});
        }
        return result;
    }

    [[nodiscard]] ControlResult<QueuedEvent> set_parameter(
        const ScalarAddress& address, double value)
    {
        FrameIndex adjustment = 0;
        const auto result = session_.set_parameter(
            {address.graph, address.input, address.key}, value, adjustment);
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

    // The v1 adapter checks ownership before parsing its MIDI query, so
    // retain that precedence. Submission itself always rechecks access.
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
    static std::vector<BusDescriptor> describe_buses(
        const std::vector<session::AudioBinding>& bindings,
        const std::vector<ChannelCount>& widths)
    {
        std::vector<BusDescriptor> result;
        result.reserve(bindings.size());
        for (std::size_t i = 0; i < bindings.size(); ++i) {
            const auto& b = bindings[i];
            result.push_back({b.identity.id, b.endpoint.graph, b.endpoint.port,
                              widths.at(i)});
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
};

} // namespace grafite::daemon
