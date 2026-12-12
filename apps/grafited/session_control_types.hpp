// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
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

} // namespace grafite::daemon
