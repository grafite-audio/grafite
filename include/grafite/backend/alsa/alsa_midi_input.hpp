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

#ifndef GRAFITE_BACKEND_ALSA_MIDI_INPUT_HPP
#define GRAFITE_BACKEND_ALSA_MIDI_INPUT_HPP

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "grafite/io/timed_midi_input.hpp"

namespace grafite::backend::alsa {

struct MidiAddress {
    int client;
    int port;
};

struct MidiSource {
    MidiAddress address;
    std::string name;
};

[[nodiscard]] std::vector<MidiSource> midi_sources();

struct MidiInputStats {
    std::uint64_t received = 0, unsupported = 0, invalid = 0;
    std::uint64_t foreign = 0, arrival_timestamps = 0;
    std::uint64_t accepted = 0, clock_unavailable = 0, time_range = 0;
    std::uint64_t full = 0, out_of_order = 0, overruns = 0;
    std::uint64_t timing_adjustments = 0;
    FrameIndex max_adjustment_frames = 0;
    int last_rejected_status = -1;
    int last_rejected_data1 = -1, last_rejected_data2 = -1;
    int error = 0;
    std::uint32_t cleanup_errors = 0;
};

/// One subscribed source, one worker and exclusive producer access to
/// borrowed TimedMidiInput. Arrival time in the process monotonic clock
/// is used explicitly, not the ALSA queue timestamp. Preserve arrival
/// order across clock-anchor changes; count forward frame adjustments.
/// Construction starts
/// the worker. Stop is terminal, joins before closing ALSA, and is
/// idempotent. Inspect stats only after stop. Control calls serialized.
/// Input/clock/queue must outlive stop. No hotplug or reconnect.
class AlsaMidiInput {
public:
    AlsaMidiInput(MidiAddress source, io::TimedMidiInput& input);
    ~AlsaMidiInput();
    AlsaMidiInput(const AlsaMidiInput&) = delete;
    AlsaMidiInput& operator=(const AlsaMidiInput&) = delete;
    void stop() noexcept;
    [[nodiscard]] MidiInputStats stats() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace grafite::backend::alsa

#endif
