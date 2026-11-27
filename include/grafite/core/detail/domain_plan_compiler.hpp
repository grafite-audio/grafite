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

#ifndef GRAFITE_CORE_DETAIL_DOMAIN_PLAN_COMPILER_HPP
#define GRAFITE_CORE_DETAIL_DOMAIN_PLAN_COMPILER_HPP

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <queue>
#include <span>
#include <stdexcept>
#include <vector>

#include "grafite/core/compiled_graph.hpp"
#include "grafite/core/domain_io.hpp"

namespace grafite::detail {

/// Shared setup implementation, independent of ExecutionDomain ownership.
template <typename GraphLookup>
void validate_domain_connections(
    GraphLookup graph,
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

        const auto& source_graph = graph(source.graph);
        const auto& destination_graph = graph(destination.graph);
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
            const auto& previous = connections[j];
            if (previous.source.graph.value == source.graph.value &&
                previous.source.port.value == source.port.value &&
                previous.destination.graph.value == destination.graph.value &&
                previous.destination.port.value == destination.port.value) {
                throw std::invalid_argument(
                    "Duplicate domain audio connection"
                );
            }
        }
    }
}

/// Compile the order only after all endpoint checks have succeeded.
template <typename GraphLookup>
[[nodiscard]]
std::vector<DomainGraphId> compile_domain_order(
    std::size_t count,
    GraphLookup graph,
    std::span<const DomainAudioConnection> connections
)
{
    validate_domain_connections(graph, connections);

    std::vector<std::vector<std::size_t>> successors(count);
    std::vector<std::size_t> indegree(count, 0);

    for (const auto& connection : connections) {
        const auto source = static_cast<std::size_t>(
            connection.source.graph.value - 1
        );
        const auto destination = static_cast<std::size_t>(
            connection.destination.graph.value - 1
        );
        successors[source].push_back(destination);
        ++indegree[destination];
    }

    std::priority_queue<
        std::size_t,
        std::vector<std::size_t>,
        std::greater<std::size_t>
    > ready;

    for (std::size_t index = 0; index < count; ++index) {
        if (indegree[index] == 0) {
            ready.push(index);
        }
    }

    std::vector<DomainGraphId> order;
    order.reserve(count);

    while (!ready.empty()) {
        const auto current = ready.top();
        ready.pop();
        order.push_back(DomainGraphId{
            static_cast<std::uint64_t>(current) + 1
        });

        for (const auto destination : successors[current]) {
            if (--indegree[destination] == 0) {
                ready.push(destination);
            }
        }
    }

    if (order.size() != count) {
        throw std::invalid_argument(
            "Cycle in execution domain graph dependencies"
        );
    }

    return order;
}

}  // namespace grafite::detail

#endif  // GRAFITE_CORE_DETAIL_DOMAIN_PLAN_COMPILER_HPP
