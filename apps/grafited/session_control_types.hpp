// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace grafite::daemon {

// Owning control-side values, independent of the wire and core types.
// Internal only; the E3 protocol and public SDK are not defined here.
// Internal control-side outcomes. No HTTP status or wire encoding here.
// These are not a public SDK or the versioned E3 protocol.
enum class ControlError {
    unknown_parameter, parameter_out_of_range, invalid_midi,
    queue_full, out_of_order, clock_unavailable, timestamp_out_of_range,
    native_midi_owned, unknown_or_non_midi_queue,
    unknown_graph, unknown_module, unknown_queue, emergency_unsupported,
    emergency_id_exhausted, mute_id_exhausted,
    stale_generation, stale_clock_epoch, schedule_too_early,
    schedule_beyond_horizon, malformed_command, unknown_stream,
    stream_limit, stream_id_exhausted, invalid_sequence, sequence_gap,
    sequence_conflict, outcome_expired, admission_indeterminate,
    stream_faulted
};

template<class T>
using ControlResult = std::variant<T, ControlError>;

struct MuteState {
    std::uint64_t request_id, completed_id;
    bool requested_muted, completed_muted;
    bool pending() const noexcept { return request_id != completed_id; }
};

struct ControlStatus {
    double sample_rate;
    std::uint64_t max_block;
    std::size_t graph_count;
    MuteState mute;
    // A clock anchor, not the current DSP or DAC position.
    std::optional<std::uint64_t> frame;
};

struct BusDescriptor {
    std::string id, graph, port;
    std::uint64_t channels;
};

struct ReadWindow {
    std::size_t offset = 0;
    std::size_t limit = static_cast<std::size_t>(-1);
    std::size_t metadata_bytes = static_cast<std::size_t>(-1);
};

template<class T>
struct ResourcePage {
    std::size_t total = 0;
    std::vector<T> items;
};

struct DirectedBusDescriptor {
    BusDescriptor bus;
    bool input;
};

struct SessionIdentity {
    std::string id, label;
    std::uint64_t schema_version;
    bool label_omitted = false;
};

struct SessionDescriptor {
    std::string id, label;
    std::uint64_t schema_version;
    std::vector<BusDescriptor> audio_inputs, audio_outputs;
};

struct GraphDescriptor {
    std::string id, label;
    bool label_omitted = false;
};

struct ModuleDescriptor {
    std::string id;
    bool panic_supported;
};

enum class QueueKind { raw_midi, parameter, mixed, unclassified };
enum class QueueSource { service, none, native_midi, merged };

struct QueueDescriptor {
    std::string id, graph, input;
    std::uint64_t capacity;
    QueueKind kind;
    bool midi, parameter;
    QueueSource source;
    // Native exclusive: one index. Merged: ascending native indices.
    // Service/none: empty. The service source has no native index.
    std::vector<unsigned> native_indices;
    bool midi_writable, cancel_supported;
};

struct ScalarChoice {
    std::int32_t value;
    std::string key;
};

struct ScalarDescriptor {
    std::string input, key, label, unit;
    double minimum, maximum, default_value, requested;
    bool writable;
    std::optional<double> applied;
    bool label_omitted = false, unit_omitted = false;
    std::vector<ScalarChoice> choices{};
};

struct GraphParameters {
    std::uint64_t applied_sequence;
    std::optional<std::uint64_t> applied_frame_end;
    std::vector<ScalarDescriptor> parameters;
    std::size_t total = 0;
};

// Opaque 128-bit run identifier; epoch is scoped to the one-shot run.
struct AdmissionCapabilities {
    std::string generation;
    std::uint64_t clock_epoch, lead_frames, horizon_frames;
};

struct ScalarAddress {
    std::string graph, input, key;
};

struct Schedule {
    std::uint64_t clock_epoch;
    // Absent: ordered arrival. Present: strict absolute frame.
    std::optional<std::uint64_t> frame;
};

struct ParameterCommand {
    ScalarAddress address;
    double value;
    Schedule schedule;
};

struct MidiCommand {
    std::string queue;
    std::array<std::uint8_t, 3> bytes;
    std::size_t size;
    Schedule schedule;
};

struct MuteCommand { bool muted; };
struct PanicCommand { std::string graph, module; };
struct CancelCommand { std::string queue; };

using Command = std::variant<ParameterCommand, MidiCommand, MuteCommand,
                             PanicCommand, CancelCommand>;

struct CommandEnvelope {
    std::string generation;
    Command command;
};

struct TimedReceipt {
    std::uint64_t clock_epoch, scheduled_frame, adjustment_frames;
};

struct OperationReceipt {
    std::uint64_t request_id;
};

using AdmissionOutcome = std::variant<TimedReceipt, OperationReceipt, ControlError>;

struct RetryLimits {
    std::size_t active_streams, retained_outcomes, max_key_bytes;
    std::uint64_t idle_timeout_ns;
};

struct StreamRegistration {
    std::uint64_t stream_id;
};

struct SequencedCommand {
    std::uint64_t stream_id, sequence;
    CommandEnvelope envelope;
};

// Outer ControlResult reports stream/envelope errors; outcome is the
// retained terminal admission result, including domain rejection.
struct SequencedReceipt {
    std::uint64_t stream_id, sequence;
    bool replayed;
    AdmissionOutcome outcome;
};

} // namespace grafite::daemon
