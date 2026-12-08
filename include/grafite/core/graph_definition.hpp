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

#ifndef GRAFITE_CORE_GRAPH_DEFINITION_HPP
#define GRAFITE_CORE_GRAPH_DEFINITION_HPP

#include <algorithm>
#include <map>
#include <set>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "grafite/core/graph.hpp"
#include "grafite/core/module_registry.hpp"

namespace grafite {

struct ModuleInstanceDefinition {
    std::string name;
    std::string type;
    ModuleConfig config;
};

struct AudioBoundaryDefinition {
    std::string name;
    ChannelCount channels = 1;
};

/// Node port indices are local to the specified direction and data type.
template <typename Index>
struct ModuleEndpoint {
    std::string node;
    Index port;
};

template <typename Source, typename Destination>
struct GraphLinkDefinition {
    Source source;
    Destination destination;
};

using AudioSource = ModuleEndpoint<AudioOutputIndex>;
using AudioDestination = ModuleEndpoint<AudioInputIndex>;
using EventSource = ModuleEndpoint<EventOutputIndex>;
using EventDestination = ModuleEndpoint<EventInputIndex>;

/// Publish a descriptor from a directly connected node parameter input.
/// This convenience supports a single destination per exposed input;
/// general fan-out/translation remains an explicit Graph operation.
struct ParameterExposureDefinition {
    std::string input;
    EventDestination destination;
    ParameterId parameter;
};

/// Expose every configured parameter of a single direct receiver.
/// Uses the same routing and duplicate checks as individual exposures.
struct ParameterBusExposureDefinition {
    std::string input;
    EventDestination destination;
};

/// Reusable setup-time recipe, independent of serialization or runtime.
/// Boundary names are scoped by kind/direction, like Graph itself.
struct GraphDefinition {
    std::vector<ModuleInstanceDefinition> nodes;
    std::vector<AudioBoundaryDefinition> audio_inputs, audio_outputs;
    std::vector<std::string> event_inputs, event_outputs;
    std::vector<GraphLinkDefinition<AudioSource, AudioDestination>>
        audio_connections;
    std::vector<GraphLinkDefinition<EventSource, EventDestination>>
        event_connections;
    std::vector<GraphLinkDefinition<std::string, AudioDestination>>
        audio_input_connections;
    std::vector<GraphLinkDefinition<AudioSource, std::string>>
        audio_output_connections;
    std::vector<GraphLinkDefinition<std::string, EventDestination>>
        event_input_connections;
    std::vector<GraphLinkDefinition<EventSource, std::string>>
        event_output_connections;
    std::vector<ParameterExposureDefinition> parameters;
    std::vector<ParameterBusExposureDefinition> parameter_buses;
};

/// Graph-local identities, retained independently of graph ownership.
/// IDs are not persistent identities and must only address this build.
struct GraphBindings {
    std::map<std::string, NodeId> nodes;
    std::map<std::string, GraphAudioInputId> audio_inputs;
    std::map<std::string, GraphAudioOutputId> audio_outputs;
    std::map<std::string, GraphEventInputId> event_inputs;
    std::map<std::string, GraphEventOutputId> event_outputs;
};

struct BuiltGraph {
    std::unique_ptr<Graph> graph;
    GraphBindings bindings;
};

struct CompiledGraphDefinition {
    CompiledGraph graph;
    GraphBindings bindings;
};

/// Stateless setup-side adapter. The ordinary Graph remains responsible
/// for port validation, connection rules, cycle detection and compilation.
class GraphBuilder {
public:
    explicit GraphBuilder(const ModuleRegistry& registry) : registry_(registry) {}

    [[nodiscard]]
    BuiltGraph build(const GraphDefinition& definition) const
    {
        BuiltGraph result{std::make_unique<Graph>(), {}};
        auto& graph = *result.graph;
        auto& ids = result.bindings;
        for (const auto& port : definition.audio_inputs) {
            ids.audio_inputs.emplace(port.name,
                graph.add_audio_input(port.name, port.channels));
        }
        for (const auto& port : definition.audio_outputs) {
            ids.audio_outputs.emplace(port.name,
                graph.add_audio_output(port.name, port.channels));
        }
        for (const auto& name : definition.event_inputs) {
            ids.event_inputs.emplace(name, graph.add_event_input(name));
        }
        for (const auto& name : definition.event_outputs) {
            ids.event_outputs.emplace(name, graph.add_event_output(name));
        }

        result.bindings = populate(graph, definition, std::move(result.bindings));
        return result;
    }

    /// Populate a private candidate with predeclared boundary ports.
    /// Bindings may alias symbolic recipe names to differently named graph
    /// boundaries, but must be a complete one-to-one typed mapping.
    /// A failed population may leave the candidate partially constructed.
    [[nodiscard]] GraphBindings populate(Graph& graph,
        const GraphDefinition& definition, GraphBindings ids) const
    {
        if (!graph.nodes().empty() || !graph.parameters().empty() ||
            !ids.nodes.empty() ||
            graph.audio_ports().size() != definition.audio_inputs.size() +
                                          definition.audio_outputs.size() ||
            graph.event_ports().size() != definition.event_inputs.size() +
                                          definition.event_outputs.size())
            throw std::invalid_argument("Expected empty graph with matching boundaries");
        std::set<std::size_t> audio_seen, event_seen;
        const auto audio = [&](const auto& defs, const auto& bindings,
                               GraphPortDirection direction) {
            if (defs.size() != bindings.size())
                throw std::invalid_argument("Audio binding count mismatch");
            for (const auto& p : defs) {
                const auto id = require(bindings, p.name).value;
                const auto it = std::find_if(graph.audio_ports().begin(),
                    graph.audio_ports().end(), [&](const auto& actual) {
                        return actual.id == id && actual.direction == direction &&
                               actual.channels == p.channels;
                    });
                if (it == graph.audio_ports().end() || !audio_seen.insert(id).second)
                    throw std::invalid_argument("Invalid predeclared audio boundary");
            }
        };
        const auto events = [&](const auto& defs, const auto& bindings,
                                GraphPortDirection direction) {
            if (defs.size() != bindings.size())
                throw std::invalid_argument("Event binding count mismatch");
            for (const auto& p : defs) {
                const auto id = require(bindings, p).value;
                const auto it = std::find_if(graph.event_ports().begin(),
                    graph.event_ports().end(), [&](const auto& actual) {
                        return actual.id == id && actual.direction == direction;
                    });
                if (it == graph.event_ports().end() || !event_seen.insert(id).second)
                    throw std::invalid_argument("Invalid predeclared event boundary");
            }
        };
        audio(definition.audio_inputs, ids.audio_inputs, GraphPortDirection::input);
        audio(definition.audio_outputs, ids.audio_outputs, GraphPortDirection::output);
        events(definition.event_inputs, ids.event_inputs, GraphPortDirection::input);
        events(definition.event_outputs, ids.event_outputs, GraphPortDirection::output);
        for (const auto& module : definition.nodes) {
            if (module.name.empty() || ids.nodes.count(module.name)) {
                throw std::invalid_argument("Invalid or duplicate node name: " +
                                            module.name);
            }
            auto& node = graph.adopt_node(registry_.create(module.type,
                                                           module.config));
            ids.nodes.emplace(module.name, node.id());
        }

        const auto node = [&](const std::string& name) -> Node& {
            return *graph.node(require(ids.nodes, name));
        };
        for (const auto& link : definition.audio_connections) {
            graph.connect(node(link.source.node), link.source.port,
                          node(link.destination.node), link.destination.port);
        }
        for (const auto& link : definition.event_connections) {
            graph.connect(node(link.source.node), link.source.port,
                          node(link.destination.node), link.destination.port);
        }
        for (const auto& link : definition.audio_input_connections) {
            graph.connect(require(ids.audio_inputs, link.source),
                          node(link.destination.node), link.destination.port);
        }
        for (const auto& link : definition.audio_output_connections) {
            graph.connect(node(link.source.node), link.source.port,
                          require(ids.audio_outputs, link.destination));
        }
        for (const auto& link : definition.event_input_connections) {
            graph.connect(require(ids.event_inputs, link.source),
                          node(link.destination.node), link.destination.port);
        }
        for (const auto& link : definition.event_output_connections) {
            graph.connect(node(link.source.node), link.source.port,
                          require(ids.event_outputs, link.destination));
        }

        const auto expose = [&](const std::string& name,
                                const EventDestination& destination,
                                const ParameterId* parameter) {
            const auto input = require(ids.event_inputs, name);
            const auto& target = node(destination.node);
            const auto index = destination.port;
            if (!target.has_port(index)) {
                throw std::invalid_argument("Unknown parameter event input");
            }
            std::size_t count = 0;
            bool matched = false;
            for (const auto& link : graph.event_input_connections()) {
                if (link.source.value != input.value) continue;
                ++count;
                if (link.destination.node_id == target.id() &&
                    link.destination.port_id == target.port_id(index)) {
                    matched = true;
                }
            }
            if (count != 1 || !matched) {
                throw std::invalid_argument(
                    "Parameter exposure requires one direct destination");
            }
            if (!target.event_input_capabilities(index).parameter)
                throw std::invalid_argument("No matching exposed parameter");
            bool found = false;
            for (const auto& descriptor : target.parameter_descriptors(index)) {
                if (!parameter || descriptor.id == *parameter) {
                    graph.expose_parameter(input, descriptor);
                    found = true;
                    if (parameter) break;
                }
            }
            if (!found) {
                throw std::invalid_argument("No matching exposed parameter");
            }
        };
        for (const auto& exposure : definition.parameters) {
            expose(exposure.input, exposure.destination, &exposure.parameter);
        }
        for (const auto& exposure : definition.parameter_buses) {
            expose(exposure.input, exposure.destination, nullptr);
        }
        return ids;
    }

    /// Build and compile fresh instances. No partial graph is returned
    /// on failure. The original definition is unchanged and reusable.
    [[nodiscard]]
    CompiledGraphDefinition compile(const GraphDefinition& definition,
                                    const ProcessSpec& spec) const
    {
        auto built = build(definition);
        auto compiled = std::move(*built.graph).compile(spec);
        return {std::move(compiled), std::move(built.bindings)};
    }

private:
    template <typename T>
    static const T& require(const std::map<std::string, T>& entries,
                            const std::string& name)
    {
        const auto it = entries.find(name);
        if (it == entries.end()) {
            throw std::invalid_argument("Unknown graph endpoint: " + name);
        }
        return it->second;
    }

    const ModuleRegistry& registry_;
};

}  // namespace grafite

#endif  // GRAFITE_CORE_GRAPH_DEFINITION_HPP
