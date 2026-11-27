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

#ifndef GRAFITE_CORE_DOMAIN_CONNECTIONS_HPP
#define GRAFITE_CORE_DOMAIN_CONNECTIONS_HPP

#include <algorithm>
#include <cstddef>
#include <span>
#include <stdexcept>

#include "grafite/core/domain_io.hpp"
#include "grafite/core/execution_domain.hpp"

namespace grafite {

/// Validates the local structure of a proposed set of audio connections.
///
/// Call only during setup. Checks graph and port existence, port direction,
/// equal channel counts, distinct source/destination graphs, and at most
/// one connection per destination input. Fan-out is allowed. Duplicate
/// connections are rejected as repeated destinations. Unconnected output
/// ports are valid sources (silence).
///
/// This is not a compiled execution plan: multi-graph cycle detection,
/// scheduling, buffer binding and transfer are separate stages. A set
/// passing this check is not necessarily acyclic. The function neither
/// stores nor activates connections, changes graph state, nor processes
/// samples. Throws std::invalid_argument for a structural violation.
inline void validate_domain_audio_connections(
    const ExecutionDomain& domain,
    std::span<const DomainAudioConnection> connections
)
{
    const auto port_channels = [](
        const CompiledGraph& graph,
        GraphPortId id,
        GraphPortDirection direction
    ) -> ChannelCount {
        const auto& ports = graph.audio_ports();
        const auto found = std::find_if(
            ports.begin(), ports.end(),
            [id, direction](const GraphAudioPort& port) {
                return port.id == id && port.direction == direction;
            }
        );
        if (found == ports.end()) {
            throw std::invalid_argument(
                "Unknown or incorrectly directed domain audio port"
            );
        }
        return found->channels;
    };

    for (std::size_t i = 0; i < connections.size(); ++i) {
        const auto& connection = connections[i];
        const auto& source = connection.source;
        const auto& destination = connection.destination;

        const auto& source_graph = domain.graph(source.graph);
        const auto& destination_graph = domain.graph(destination.graph);
        if (source.graph.value == destination.graph.value) {
            throw std::invalid_argument(
                "Domain audio connection must cross graph boundaries"
            );
        }

        const auto source_channels = port_channels(
            source_graph, source.port.value, GraphPortDirection::output
        );
        const auto destination_channels = port_channels(
            destination_graph, destination.port.value,
            GraphPortDirection::input
        );
        if (source_channels != destination_channels) {
            throw std::invalid_argument(
                "Incompatible domain audio connection channel counts"
            );
        }

        for (std::size_t j = 0; j < i; ++j) {
            const auto& previous = connections[j].destination;
            if (previous.graph.value == destination.graph.value &&
                previous.port.value == destination.port.value) {
                throw std::invalid_argument(
                    "Domain audio input already has a source"
                );
            }
        }
    }
}

}  // namespace grafite

#endif  // GRAFITE_CORE_DOMAIN_CONNECTIONS_HPP
