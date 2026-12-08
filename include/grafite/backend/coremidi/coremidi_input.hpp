// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
//
// A modular C++ framework for real-time and offline audio/DSP processing.
// GRAFITE is designed as a flexible foundation for building modular,
// reusable, and interoperable audio applications and processing components.
//
// Copyright (c) 2026 GRAFITE contributors.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//
// This file is part of GRAFITE and is distributed under the terms of the
// GNU Lesser General Public License. See the LICENSE file for details.
// =============================================================================

#ifndef GRAFITE_BACKEND_COREMIDI_INPUT_HPP
#define GRAFITE_BACKEND_COREMIDI_INPUT_HPP

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "grafite/io/midi_packet_input.hpp"

namespace grafite::backend::coremidi {

struct MidiSource {
    std::uint32_t endpoint;
    std::string name;
    std::optional<std::int32_t> unique_id{};
};

[[nodiscard]] std::vector<MidiSource> sources();

struct InputStats {
    io::MidiPacketStats packets;
    std::uint64_t callbacks = 0;
    std::uint64_t busy_callbacks = 0;
    std::uint64_t busy_packets = 0;
    std::uint32_t cleanup_errors = 0;
    // Shutdown callbacks may arrive after close; these atomic snapshots
    // count lifecycle rejection, not an active-stream processing error.
    std::uint64_t closed_callbacks = 0;
    std::uint64_t closed_packets = 0;
};

/// One selected source and exclusive serialized access to a borrowed
/// TimedMidiInput (and its queue). Construction connects immediately.
/// Stop/destruction are control-thread-only, idempotent and terminal.
/// The borrowed input/clock/queue must outlive stop(). Read stats after
/// stop; no concurrent control calls. No automatic hotplug/reconnect.
class CoreMidiInput {
public:
    CoreMidiInput(std::uint32_t endpoint, io::TimedMidiInput& input);
    ~CoreMidiInput();
    CoreMidiInput(const CoreMidiInput&) = delete;
    CoreMidiInput& operator=(const CoreMidiInput&) = delete;

    void stop() noexcept;
    [[nodiscard]] InputStats stats() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace grafite::backend::coremidi

#endif  // GRAFITE_BACKEND_COREMIDI_INPUT_HPP
