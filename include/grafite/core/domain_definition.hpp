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

#ifndef GRAFITE_CORE_DOMAIN_DEFINITION_HPP
#define GRAFITE_CORE_DOMAIN_DEFINITION_HPP

#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "grafite/core/execution_domain.hpp"
#include "grafite/core/graph_definition.hpp"

namespace grafite {

struct GraphInstanceDefinition {
    std::string name;
    GraphDefinition definition;
};

/// Name of a graph and one of its boundary ports. Direction and data
/// type are determined by the enclosing route or binding.
struct GraphBoundaryEndpoint {
    std::string graph;
    std::string port;
};

using DomainAudioLinkDefinition =
    GraphLinkDefinition<GraphBoundaryEndpoint, GraphBoundaryEndpoint>;

struct DomainDelayedAudioLinkDefinition {
    GraphBoundaryEndpoint source, destination;
    FrameCount delay_frames = 0;
};

/// One fixed execution domain. Registration order determines graph IDs;
/// the existing domain compiler determines the actual processing order.
struct DomainDefinition {
    std::vector<GraphInstanceDefinition> graphs;
    std::vector<DomainAudioLinkDefinition> audio_connections;
    std::vector<DomainDelayedAudioLinkDefinition> delayed_audio_connections;
};

struct DomainGraphBinding {
    DomainGraphId id;
    GraphBindings ports;
};

/// Setup-side qualified addresses for one particular compiled domain.
/// No persistent identity or runtime string resolution.
struct DomainBindings {
    std::map<std::string, DomainGraphBinding> graphs;

    [[nodiscard]]
    const DomainGraphBinding& graph(const std::string& name) const
    {
        const auto it = graphs.find(name);
        if (it == graphs.end()) {
            throw std::invalid_argument("Unknown domain graph: " + name);
        }
        return it->second;
    }

    [[nodiscard]]
    DomainAudioInputAddress audio_input(const GraphBoundaryEndpoint& ep) const
    {
        const auto& g = graph(ep.graph);
        return {g.id, port(g.ports.audio_inputs, ep)};
    }

    [[nodiscard]]
    DomainAudioOutputAddress audio_output(const GraphBoundaryEndpoint& ep) const
    {
        const auto& g = graph(ep.graph);
        return {g.id, port(g.ports.audio_outputs, ep)};
    }

    [[nodiscard]]
    DomainEventInputAddress event_input(const GraphBoundaryEndpoint& ep) const
    {
        const auto& g = graph(ep.graph);
        return {g.id, port(g.ports.event_inputs, ep)};
    }

    [[nodiscard]]
    DomainEventOutputAddress event_output(const GraphBoundaryEndpoint& ep) const
    {
        const auto& g = graph(ep.graph);
        return {g.id, port(g.ports.event_outputs, ep)};
    }

private:
    template <typename T>
    static T port(const std::map<std::string, T>& ports,
                  const GraphBoundaryEndpoint& ep)
    {
        const auto it = ports.find(ep.port);
        if (it == ports.end()) {
            throw std::invalid_argument("Unknown domain port: " +
                                        ep.graph + "/" + ep.port);
        }
        return it->second;
    }
};

struct BuiltDomain {
    ExecutionDomain domain;
    DomainBindings bindings;
};

/// Setup only. The registry must outlive the builder. Every build
/// creates independent instances using the same processing spec.
class DomainBuilder {
public:
    explicit DomainBuilder(const ModuleRegistry& registry)
        : graphs_(registry) {}

    [[nodiscard]]
    BuiltDomain build(const DomainDefinition& definition,
                      const ProcessSpec& spec) const
    {
        if (definition.graphs.empty()) {
            throw std::invalid_argument("Domain requires at least one graph");
        }
        DomainBindings bindings;
        std::vector<CompiledGraph> compiled;
        compiled.reserve(definition.graphs.size());
        for (const auto& member : definition.graphs) {
            if (member.name.empty() || bindings.graphs.count(member.name)) {
                throw std::invalid_argument("Invalid or duplicate graph name: " +
                                            member.name);
            }
            auto built = graphs_.compile(member.definition, spec);
            const DomainGraphId id{
                static_cast<std::uint64_t>(compiled.size()) + 1};
            bindings.graphs.emplace(member.name,
                DomainGraphBinding{id, std::move(built.bindings)});
            compiled.push_back(std::move(built.graph));
        }

        std::vector<DomainAudioConnection> routes;
        routes.reserve(definition.audio_connections.size());
        for (const auto& link : definition.audio_connections) {
            routes.push_back({bindings.audio_output(link.source),
                              bindings.audio_input(link.destination)});
        }

        std::vector<DomainDelayedAudioConnection> delayed;
        delayed.reserve(definition.delayed_audio_connections.size());
        for (const auto& link : definition.delayed_audio_connections) {
            delayed.push_back({bindings.audio_output(link.source),
                               bindings.audio_input(link.destination),
                               link.delay_frames});
        }

        // Move each graph once into the existing domain constructor.
        // Its compiler validates channels, duplicates and cycles, and
        // binds the same-block and delayed copy/accumulation operations.
        auto primary = std::move(compiled.front());
        std::vector<CompiledGraph> additional;
        additional.reserve(compiled.size() - 1);
        for (std::size_t i = 1; i < compiled.size(); ++i) {
            additional.push_back(std::move(compiled[i]));
        }
        return {ExecutionDomain(std::move(primary), std::move(additional),
                                routes, delayed), std::move(bindings)};
    }

private:
    GraphBuilder graphs_;
};

}  // namespace grafite

#endif  // GRAFITE_CORE_DOMAIN_DEFINITION_HPP
