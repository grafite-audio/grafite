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

#ifndef GRAFITE_CORE_DOMAIN_EXECUTION_PLAN_HPP
#define GRAFITE_CORE_DOMAIN_EXECUTION_PLAN_HPP

#include <cstddef>
#include <functional>
#include <queue>
#include <span>
#include <stdexcept>
#include <vector>

#include "grafite/core/domain_connections.hpp"

namespace grafite {

/// Compiles a deterministic topological order for all member graphs.
///
/// Setup only: validates the proposed audio connections, then applies
/// Kahn's algorithm. Among ready graphs the lowest domain-local ID wins,
/// independently of descriptor order. Isolated graphs are included.
/// Multiple connections between the same pair of graphs are counted
/// and released individually.
///
/// Throws std::invalid_argument for invalid connections or cycles.
/// The returned IDs are scoped to this domain's fixed membership.
/// This function neither installs an execution plan nor binds buffers,
/// changes graph identity, or activates audio transfer.
[[nodiscard]]
inline std::vector<DomainGraphId> compile_domain_execution_order(
    const ExecutionDomain& domain,
    std::span<const DomainAudioConnection> connections
)
{
    validate_domain_audio_connections(domain, connections);

    const auto count = domain.graph_count();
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

}  // namespace grafite

#endif  // GRAFITE_CORE_DOMAIN_EXECUTION_PLAN_HPP
