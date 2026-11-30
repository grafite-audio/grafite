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

#ifndef GRAFITE_CORE_DOMAIN_IO_HPP
#define GRAFITE_CORE_DOMAIN_IO_HPP

#include <cstdint>

#include "grafite/core/graph_io.hpp"

namespace grafite {

/// Graph identifier local to a fixed-membership execution domain.
/// Zero is invalid; positive values follow registration order.
struct DomainGraphId {
    std::uint64_t value = 0;
};

inline constexpr DomainGraphId primary_domain_graph_id{1};

/// Qualified address of an external graph audio input.
struct DomainAudioInputAddress {
    DomainGraphId graph;
    GraphAudioInputId port;
};

/// Qualified address of an external graph audio output.
struct DomainAudioOutputAddress {
    DomainGraphId graph;
    GraphAudioOutputId port;
};

/// Qualified address of an external graph event input.
struct DomainEventInputAddress {
    DomainGraphId graph;
    GraphEventInputId port;
};

/// Qualified address of an external graph event output.
struct DomainEventOutputAddress {
    DomainGraphId graph;
    GraphEventOutputId port;
};

/// Declarative audio dependency between two member graphs.
/// Does not activate routing or change the execution order.
struct DomainAudioConnection {
    DomainAudioOutputAddress source;
    DomainAudioInputAddress destination;
};

}  // namespace grafite

#endif  // GRAFITE_CORE_DOMAIN_IO_HPP
