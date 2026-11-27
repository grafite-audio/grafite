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

#include <span>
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
    return detail::compile_domain_order(
        domain.graph_count(),
        [&domain](DomainGraphId id) -> const CompiledGraph& {
            return domain.graph(id);
        },
        connections
    );
}

}  // namespace grafite

#endif  // GRAFITE_CORE_DOMAIN_EXECUTION_PLAN_HPP
