// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_EVENT_INPUT_CAPABILITIES_HPP
#define GRAFITE_EVENT_INPUT_CAPABILITIES_HPP

namespace grafite::event {

/// Advertised public ingress capabilities, not a filter on EventBuffer.
/// False/false means no supported control protocol is advertised.
/// MIDI denotes short MIDI 1.0 events, not support for every message.
struct InputCapabilities {
    bool midi = false;
    bool parameter = false;

    bool operator==(const InputCapabilities&) const noexcept = default;
};

/// Setup-side propagation shared by structural and symbolic graphs.
/// All direct destinations must advertise MIDI; an empty fan-out
/// never establishes MIDI support. Parameter control requires explicit
/// descriptor exposures, checked by the declarative graph builder.
class BoundaryInputCapabilities {
public:
    void include_destination(InputCapabilities capabilities) noexcept
    {
        connected_ = true;
        all_midi_ = all_midi_ && capabilities.midi;
    }

    void expose_parameter() noexcept { exposed_parameter_ = true; }

    [[nodiscard]] InputCapabilities resolve() const noexcept
    {
        return {connected_ && all_midi_, exposed_parameter_};
    }

private:
    bool connected_ = false;
    bool all_midi_ = true;
    bool exposed_parameter_ = false;
};

}  // namespace grafite::event

#endif  // GRAFITE_EVENT_INPUT_CAPABILITIES_HPP
