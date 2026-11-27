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

#include <span>

#include "grafite/core/detail/domain_plan_compiler.hpp"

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
    detail::validate_domain_connections(
        [&domain](DomainGraphId id) -> const CompiledGraph& {
            return domain.graph(id);
        },
        connections
    );
}

}  // namespace grafite

#endif  // GRAFITE_CORE_DOMAIN_CONNECTIONS_HPP
