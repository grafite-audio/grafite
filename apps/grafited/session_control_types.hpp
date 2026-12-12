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

struct SessionDescriptor {
    std::string id, label;
    std::uint64_t schema_version;
    std::vector<BusDescriptor> audio_inputs, audio_outputs;
};

struct GraphDescriptor {
    std::string id, label;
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

struct ScalarDescriptor {
    std::string input, key, label, unit;
    double minimum, maximum, default_value, requested;
    bool writable;
    std::optional<double> applied;
};

struct GraphParameters {
    std::uint64_t applied_sequence;
    std::optional<std::uint64_t> applied_frame_end;
    std::vector<ScalarDescriptor> parameters;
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

} // namespace grafite::daemon
