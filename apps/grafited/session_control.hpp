// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <variant>

#include "session_runtime.hpp"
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
                   Mute& mute) noexcept
        : session_(session), emergency_(emergency), mute_(mute) {}

    SessionControl(const SessionControl&) = delete;
    SessionControl& operator=(const SessionControl&) = delete;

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
    Mute& mute_;
};

} // namespace grafite::daemon
