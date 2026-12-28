// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
//
// A modular C++ framework for real-time and offline audio/DSP processing.
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_SESSION_DEFINITION_HPP
#define GRAFITE_SESSION_SESSION_DEFINITION_HPP

#include <algorithm>
#include <cmath>
#include <optional>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <functional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "grafite/core/composite_node.hpp"
#include "grafite/dsp/polyphonic_voice.hpp"
#include "grafite/runtime/runtime_definition.hpp"
#include "grafite/event/parameter_event.hpp"
#include "grafite/session/module_contract.hpp"
#include "grafite/session/voice_interface.hpp"

namespace grafite::session {

inline constexpr std::uint32_t current_schema_version = 2;

struct Identity {
    std::string id;
    std::string label; // presentation only; may be empty or non-unique
};

struct ModuleDefinition {
    Identity identity;
    std::string type;
    ContractVersion contract_version{};
    ModuleConfig config;
};

struct AudioBoundary {
    Identity identity;
    ChannelCount channels = 1;
};

/// The enclosing link determines the port kind/direction.
struct Endpoint {
    std::string module, port;
};

template<class Source, class Destination>
using Link = GraphLinkDefinition<Source, Destination>;

struct ParameterExposure {
    std::string input; // graph event boundary ID
    Endpoint destination;
    std::string parameter; // ParameterDescriptor::key, not ParameterId
};

struct ParameterBusExposure {
    std::string input;
    Endpoint destination;
};

struct GraphDefinition {
    Identity identity;
    std::vector<ModuleDefinition> modules;
    std::vector<AudioBoundary> audio_inputs, audio_outputs;
    std::vector<Identity> event_inputs, event_outputs;
    std::vector<Link<Endpoint, Endpoint>> audio_connections, event_connections;
    std::vector<Link<std::string, Endpoint>> audio_input_connections,
        event_input_connections;
    std::vector<Link<Endpoint, std::string>> audio_output_connections,
        event_output_connections;
    std::vector<ParameterExposure> parameters;
    std::vector<ParameterBusExposure> parameter_buses;
};

/// Fixed voice-pool settings; MIDI channel is zero-based.
struct PolyphonyDefinition {
    std::size_t voices = 8;
    std::size_t reserve = 0;
    ChannelCount channels = 2;
    unsigned channel = 0;
    double master_gain = 0.1;
    double bend_range = 2;
    double smoothing_seconds = 0;
    std::string mix = "capacity";
    double steal_seconds = 0;
    double overlap_seconds = 0.010;
    VoiceInterface voice_interface{};
    // Omission preserves legacy receiver-local keys. Opt in to stable
    // bus-qualified public keys without changing receiver-local IDs.
    std::optional<std::string> parameter_keys;
};

/// A session-local module type with fixed constructor configuration.
/// Boundary identities form the public symbolic port contract.
struct CompositeDefinition {
    std::string type;
    ContractVersion contract_version{};
    GraphDefinition graph;
    std::optional<PolyphonyDefinition> polyphony = std::nullopt;
};

/// Setup-side structural limits, not a byte or DSP CPU quota. Expanded
/// units count nodes, boundary channels/ports, links and exposures.
struct CompositionLimits {
    std::size_t max_templates = 64;
    std::size_t max_depth = 8;
    std::size_t max_expanded_units = 16384;
};

/// Existing symbolic graph-boundary addresses contain no runtime IDs.
using BoundaryEndpoint = GraphBoundaryEndpoint;

struct AudioBinding {
    Identity identity;
    BoundaryEndpoint endpoint;
};

struct EventQueue {
    Identity identity;
    BoundaryEndpoint input;
    std::size_t capacity = 256;
};

/// Graph ID / event boundary ID / parameter key.
using ParameterAddress = std::tuple<std::string, std::string, std::string>;

/// Sparse initial target override, in the descriptor's physical unit.
/// This is configuration, not a serialized pending event or DSP state.
struct ParameterValue {
    std::string graph, input, parameter;
    double value = 0;
    ParameterAddress address() const { return {graph, input, parameter}; }
};

/// Typed persistent configuration only. No driver handles, native device
/// indices, credentials, event contents or transient DSP state.
struct SessionDefinition {
    std::uint32_t schema_version = current_schema_version;
    Identity identity;
    ProcessSpec processing{48000, 512, 256};
    std::vector<GraphDefinition> graphs;
    std::vector<Link<BoundaryEndpoint, BoundaryEndpoint>> audio_connections;
    // Order intentionally determines logical driver bus order.
    std::vector<AudioBinding> audio_inputs, audio_outputs;
    std::vector<EventQueue> event_inputs;
    std::vector<ParameterValue> parameter_state;
    std::vector<CompositeDefinition> composites;
    // Explicit fixed-frame domain links; no serialized delay history.
    std::vector<DomainDelayedAudioLinkDefinition> delayed_audio_connections;
};

/// Semantic destination plus a build-side typed local port index.
struct ParameterBinding {
    std::string module, port, type;
    ContractVersion contract_version{};
    EventInputIndex event_input;
    ContractVersion provided_contract_version{};
    std::optional<std::uint32_t> compatible_since_minor = std::nullopt;
};

struct InitialParameter {
    std::string queue;
    ParameterId id;
    double value;
};

/// Setup-side conversion result. IDs here refer to the current contract
/// and build only. Do not serialize this intermediate representation.
struct ResolvedSession {
    ProcessSpec processing;
    runtime::RuntimeDefinition runtime;
    std::map<std::string, std::size_t> audio_inputs, audio_outputs;
    std::map<ParameterAddress, ParameterDescriptor> parameters;
    std::map<ParameterAddress, ParameterBinding> parameter_bindings;
    // Graph ID / event input ID. Queues refer to this authoritative
    // resolved boundary metadata rather than declaring a second schema.
    std::map<std::pair<std::string, std::string>, event::InputCapabilities>
        event_inputs;
    std::vector<InitialParameter> initial_parameters;
    // Own the augmented registry for resolved hierarchical recipes.
    std::shared_ptr<const ModuleRegistry> composition_registry;

    [[nodiscard]] event::InputCapabilities event_input_capabilities(
        const BoundaryEndpoint& input
    ) const
    {
        return event_inputs.at({input.graph, input.port});
    }

    /// A declared external queue is required for a restorable target.
    const runtime::EventQueueDefinition* parameter_queue(
        const ParameterAddress& address) const noexcept
    {
        for (const auto& queue : runtime.event_inputs)
            if (queue.input.graph == std::get<0>(address) &&
                queue.input.port == std::get<1>(address)) return &queue;
        return nullptr;
    }

    const ParameterDescriptor& parameter(const ParameterAddress& address) const
    {
        const auto it = parameters.find(address);
        if (it == parameters.end())
            throw std::invalid_argument("Unknown exposed session parameter");
        return it->second;
    }
};

struct BuiltSession {
    ResolvedSession resolved;
    runtime::BuiltRuntime runtime;
};

/// Control-side adapter. The caller owns both registries and keeps them
/// unchanged during resolution/build. No mutation of an active runtime.
/// resolve() checks symbolic contracts; build() additionally runs the
/// existing graph/domain/runtime validators and prepares a fresh host.
class SessionBuilder {
public:
    SessionBuilder(const ModuleRegistry& registry,
                   const ModuleContracts& contracts,
                   CompositionLimits limits = {}) noexcept
        : registry_(registry), contracts_(contracts), limits_(limits) {}

    ResolvedSession resolve(const SessionDefinition& definition) const
    {
        if (definition.composites.empty()) return resolve_flat(definition);
        const auto& spec = definition.processing;
        if (!std::isfinite(spec.sample_rate) || spec.sample_rate <= 0 ||
            !spec.max_block_size || !spec.max_events_per_port)
            throw std::invalid_argument("Invalid session processing configuration");
        auto candidate = prepare_composites(definition);
        auto result = SessionBuilder(*candidate.registry, candidate.contracts,
                                     limits_).resolve_flat(definition);
        result.composition_registry = std::move(candidate.registry);
        return result;
    }

private:
    ResolvedSession resolve_flat(const SessionDefinition& definition) const
    {
        if (definition.schema_version != current_schema_version)
            throw std::invalid_argument("Unsupported session schema version: " +
                                        std::to_string(definition.schema_version));
        require_key(definition.identity.id, "session");
        const auto spec = definition.processing;
        if (!std::isfinite(spec.sample_rate) || spec.sample_rate <= 0 ||
            !spec.max_block_size || !spec.max_events_per_port)
            throw std::invalid_argument("Invalid session processing configuration");
        if (definition.graphs.empty())
            throw std::invalid_argument("Session requires at least one graph");

        ResolvedSession result{};
        result.processing = spec;
        std::set<std::string> graph_ids;
        for (const auto& graph : definition.graphs) {
            insert_identity(graph_ids, graph.identity, "graph");
            try {
                result.runtime.domain.graphs.push_back(
                    {graph.identity.id, resolve_graph(graph, result)});
            } catch (const std::invalid_argument& error) {
                throw std::invalid_argument("Graph " + graph.identity.id +
                                            ": " + error.what());
            }
        }
        for (const auto& link : definition.audio_connections) {
            check_boundary(definition, link.source, PortKind::audio_output);
            check_boundary(definition, link.destination, PortKind::audio_input);
            result.runtime.domain.audio_connections.push_back(link);
        }
        for (const auto& link : definition.delayed_audio_connections) {
            check_boundary(definition, link.source, PortKind::audio_output);
            check_boundary(definition, link.destination, PortKind::audio_input);
            result.runtime.domain.delayed_audio_connections.push_back(link);
        }
        resolve_audio_bindings(definition, definition.audio_inputs,
            PortKind::audio_input, result.audio_inputs,
            result.runtime.audio_inputs);
        resolve_audio_bindings(definition, definition.audio_outputs,
            PortKind::audio_output, result.audio_outputs,
            result.runtime.audio_outputs);
        std::set<std::string> queue_ids;
        std::set<std::pair<std::string, std::string>> queue_targets;
        for (const auto& queue : definition.event_inputs) {
            insert_identity(queue_ids, queue.identity, "event queue");
            check_boundary(definition, queue.input, PortKind::event_input);
            if (!queue.capacity ||
                queue.capacity == std::numeric_limits<std::size_t>::max() ||
                !queue_targets.emplace(queue.input.graph, queue.input.port).second)
                throw std::invalid_argument("Invalid or duplicate queue target: " +
                                            queue.identity.id);
            result.runtime.event_inputs.push_back(
                {queue.identity.id, queue.input, queue.capacity});
        }
        // Validate the entire initial patch before constructing any host.
        std::set<ParameterAddress> seen;
        std::map<std::string, std::size_t> counts;
        for (const auto& target : definition.parameter_state) {
            const auto address = target.address();
            if (!seen.insert(address).second)
                throw std::invalid_argument("Duplicate initial parameter");
            const auto& descriptor = result.parameter(address);
            if (!descriptor.accepts(target.value))
                throw std::invalid_argument("Initial parameter out of range: " +
                                            target.parameter);
            const auto* queue = result.parameter_queue(address);
            if (!queue)
                throw std::invalid_argument("Initial parameter requires event queue");
            const auto count = ++counts[queue->name];
            if (count > queue->capacity || count > spec.max_events_per_port)
                throw std::invalid_argument("Initial parameter capacity exceeded");
            result.initial_parameters.push_back(
                {queue->name, descriptor.id, target.value});
        }
        return result;
    }

public:
    BuiltSession build(const SessionDefinition& definition) const
    {
        auto resolved = resolve(definition);
        try {
            const auto& modules = resolved.composition_registry
                ? *resolved.composition_registry : registry_;
            auto built = runtime::RuntimeBuilder(modules).build(
                resolved.runtime, resolved.processing);
            // Fresh empty queues; initialize at frame zero before any
            // producer or driver starts. If construction fails, only the
            // private candidate is discarded.
            for (const auto& p : resolved.initial_parameters) {
                if (built.event_queues.at(p.queue)->submit(0,
                        event::ParameterEvent::make_initial(0, p.id, p.value)) !=
                    event::SubmitResult::accepted)
                    throw std::logic_error("Initial parameter submission failed");
            }
            return {std::move(resolved), std::move(built)};
        } catch (const std::invalid_argument& error) {
            throw std::invalid_argument("Session " + definition.identity.id +
                                        ": " + error.what());
        }
    }

private:
    struct CompositionState {
        std::shared_ptr<ModuleRegistry> registry;
        ModuleContracts contracts;
    };

    CompositionState prepare_composites(const SessionDefinition& d) const
    {
        if (d.schema_version != current_schema_version ||
            d.composites.size() > limits_.max_templates ||
            !limits_.max_depth || !limits_.max_expanded_units)
            throw std::invalid_argument("Invalid composition limits or schema");
        std::map<std::string, const CompositeDefinition*> definitions;
        for (const auto& item : d.composites) {
            require_key(item.type, "composite type");
            require_key(item.graph.identity.id, "composite graph");
            if (!item.contract_version || registry_.find(item.type) ||
                !definitions.emplace(item.type, &item).second)
                throw std::invalid_argument("Invalid or duplicate composite: " +
                                            item.type);
        }
        // Validate the dependency DAG and expanded cost before creating
        // any composite factory. Include unused templates in the budget.
        struct Cost { std::size_t units = 0, depth = 0; };
        std::map<std::string, Cost> costs;
        std::set<std::string> visiting;
        std::vector<const CompositeDefinition*> order;
        const auto add = [&](std::size_t& total, std::size_t n) {
            if (n > limits_.max_expanded_units - total)
                throw std::invalid_argument("Composition expansion limit");
            total += n;
        };
        std::function<Cost(const GraphDefinition&, std::size_t)> graph_cost;
        std::function<Cost(const CompositeDefinition&, std::size_t)> visit;
        graph_cost = [&](const GraphDefinition& graph, std::size_t level) {
            Cost cost;
            for (const auto& module : graph.modules) {
                add(cost.units, 1);
                const auto found = definitions.find(module.type);
                if (found == definitions.end()) continue;
                if (!module.config.empty() ||
                    module.contract_version != found->second->contract_version)
                    throw std::invalid_argument("Invalid composite instance: " +
                                                module.type);
                const auto child = visit(*found->second, level + 1);
                add(cost.units, child.units);
                cost.depth = std::max(cost.depth, child.depth);
            }
            for (const auto* group : {&graph.audio_inputs, &graph.audio_outputs})
                for (const auto& port : *group) {
                    add(cost.units, 1);
                    add(cost.units, port.channels);
                }
            for (const auto n : {graph.event_inputs.size(),
                    graph.event_outputs.size(), graph.audio_connections.size(),
                    graph.event_connections.size(),
                    graph.audio_input_connections.size(),
                    graph.audio_output_connections.size(),
                    graph.event_input_connections.size(),
                    graph.event_output_connections.size(),
                    graph.parameters.size(), graph.parameter_buses.size()})
                add(cost.units, n);
            return cost;
        };
        visit = [&](const CompositeDefinition& item, std::size_t level) {
            if (level > limits_.max_depth)
                throw std::invalid_argument("Composition depth limit");
            if (const auto it = costs.find(item.type); it != costs.end()) {
                if (it->second.depth > limits_.max_depth - level + 1)
                    throw std::invalid_argument("Composition depth limit");
                return it->second;
            }
            if (!visiting.insert(item.type).second)
                throw std::invalid_argument("Recursive composite: " + item.type);
            auto cost = graph_cost(item.graph, level);
            if (item.polyphony) {
                const auto& p = *item.polyphony;
                validate_polyphony(p);
                const auto slots = p.voices + p.reserve;
                if (cost.units > limits_.max_expanded_units / slots)
                    throw std::invalid_argument("Voice expansion limit");
                cost.units *= slots;
            }
            ++cost.depth;
            visiting.erase(item.type);
            costs.emplace(item.type, cost);
            order.push_back(&item);
            return cost;
        };
        std::size_t total = 0;
        for (const auto& item : d.composites)
            add(total, visit(item, 1).units);
        for (const auto& graph : d.graphs)
            add(total, graph_cost(graph, 0).units);

        CompositionState candidate{
            std::make_shared<ModuleRegistry>(registry_), contracts_};
        for (const auto* item : order) {
            ResolvedSession child;
            auto recipe = SessionBuilder(*candidate.registry,
                candidate.contracts, limits_).resolve_graph(item->graph, child);
            // Snapshot by value: existing factories own their dependencies.
            // No lambda captures a temporary builder or mutable catalog.
            auto dependencies =
                std::make_shared<const ModuleRegistry>(*candidate.registry);
            ModuleFactory factory;
            ModuleContract contract{item->type, item->contract_version,
                                    {}, {}, {}, {}};
            if (item->polyphony) {
                factory = voice_factory(dependencies, std::move(recipe),
                                        *item->polyphony, d.processing);
                contract.audio_outputs = {"audio"};
                contract.event_inputs = {"midi", "parameters"};
            } else {
                // Validate unused templates too, including graph cycles,
                // channel compatibility and prepare-time constraints.
                (void)GraphBuilder(*dependencies).compile(recipe, d.processing);
                factory = [dependencies, recipe = std::move(recipe)](
                    const ModuleConfig&) {
                    return std::make_unique<CompositeNode>(
                        [dependencies, recipe] {
                            return GraphBuilder(*dependencies).build(recipe).graph;
                        });
                };
                for (const auto& p : item->graph.audio_inputs)
                    contract.audio_inputs.push_back(p.identity.id);
                for (const auto& p : item->graph.audio_outputs)
                    contract.audio_outputs.push_back(p.identity.id);
                for (const auto& p : item->graph.event_inputs)
                    contract.event_inputs.push_back(p.id);
                for (const auto& p : item->graph.event_outputs)
                    contract.event_outputs.push_back(p.id);
            }
            candidate.registry->register_module(
                {item->type, item->graph.identity.label.empty()
                    ? item->type : item->graph.identity.label, {}},
                std::move(factory));
            candidate.contracts.add(std::move(contract));
            (void)candidate.contracts.resolve(*candidate.registry,
                item->type, item->contract_version, {});
        }
        return candidate;
    }

    static dsp::VoiceMix voice_mix(const std::string& mix)
    {
        if (mix == "capacity") return dsp::VoiceMix::capacity;
        if (mix == "root_capacity") return dsp::VoiceMix::root_capacity;
        if (mix == "unity") return dsp::VoiceMix::unity;
        throw std::invalid_argument("Unknown voice mix: " + mix);
    }

    static void validate_polyphony(const PolyphonyDefinition& p)
    {
        require_voice_interface(p.voice_interface);
        if (p.parameter_keys && *p.parameter_keys != "local" &&
            *p.parameter_keys != "qualified")
            throw std::invalid_argument("Invalid voice parameter key mode");
        if (!p.voices || p.voices > dsp::VoiceAllocator::max_voices ||
            p.reserve > dsp::PolyphonicVoiceNode::max_reserve_voices ||
            !p.channels || p.channel > 15 ||
            !std::isfinite(p.master_gain) || p.master_gain < 0 ||
            p.master_gain > 1 || !std::isfinite(p.bend_range) ||
            p.bend_range < 0 || p.bend_range > 24 ||
            !std::isfinite(p.smoothing_seconds) || p.smoothing_seconds < 0 ||
            !std::isfinite(p.steal_seconds) || p.steal_seconds < 0 ||
            p.steal_seconds > 0.1 || (p.reserve && !p.steal_seconds) ||
            !std::isfinite(p.overlap_seconds) || p.overlap_seconds <= 0 ||
            p.overlap_seconds > 0.1)
            throw std::invalid_argument("Invalid declarative voice configuration");
        (void)voice_mix(p.mix);
    }

    /// Resolve symbolic voice boundaries and shared parameters once.
    /// No extra CompositeNode layer or DSP copy is inserted per voice.
    static ModuleFactory voice_factory(
        std::shared_ptr<const ModuleRegistry> dependencies,
        grafite::GraphDefinition recipe, PolyphonyDefinition p,
        const ProcessSpec& spec)
    {
        const auto require_audio = [](const auto& group, const char* name,
                                      ChannelCount channels) {
            const auto it = std::find_if(group.begin(), group.end(),
                [&](const auto& port) { return port.name == name; });
            if (it == group.end() || it->channels != channels)
                throw std::invalid_argument(std::string("Invalid voice boundary: ") +
                                            name);
        };
        if (recipe.audio_inputs.size() != midi1_voice_inputs.size() ||
            recipe.audio_outputs.size() != midi1_voice_outputs.size() ||
            !recipe.event_outputs.empty())
            throw std::invalid_argument("Invalid voice boundary counts");
        for (const auto* name : midi1_voice_inputs)
            require_audio(recipe.audio_inputs, name, 1);
        require_audio(recipe.audio_outputs, "audio", p.channels);
        require_audio(recipe.audio_outputs, "complete", 1);

        // Probe the recipe with ordinary GraphBuilder validation. Each
        // declared event input must expose a direct parameter receiver.
        auto probe = GraphBuilder(*dependencies).build(recipe);
        std::vector<dsp::VoiceParameterBus> buses;
        std::set<std::string> keys{"master_gain"};
        std::uint32_t next_id = 2;
        for (const auto& name : recipe.event_inputs) {
            dsp::VoiceParameterBus bus{name, {}};
            const auto input = probe.bindings.event_inputs.at(name);
            std::vector<ParameterDescriptor> descriptors;
            for (const auto& entry : probe.graph->parameters())
                if (entry.input.value == input.value)
                    descriptors.push_back(entry.descriptor);
            std::sort(descriptors.begin(), descriptors.end(),
                [](const auto& a, const auto& b) { return a.key < b.key; });
            if (descriptors.empty() || descriptors.size() > spec.max_events_per_port)
                throw std::invalid_argument("Invalid voice parameter bus: " + name);
            for (auto descriptor : descriptors) {
                if (p.parameter_keys == "qualified") {
                    descriptor.key = name + "." + descriptor.key;
                    require_key(descriptor.key, "qualified voice parameter");
                }
                if (!keys.insert(descriptor.key).second)
                    throw std::invalid_argument("Duplicate voice parameter key: " +
                                                descriptor.key);
                const auto child_id = descriptor.id;
                descriptor.id = ParameterId{next_id++};
                bus.routes.push_back({std::move(descriptor), child_id});
            }
            buses.push_back(std::move(bus));
        }
        // Validate even unused voice templates against the current spec.
        for (const auto* name : midi1_voice_outputs) {
            const auto id = probe.bindings.audio_outputs.at(name);
            const auto& links = probe.graph->audio_output_connections();
            if (std::none_of(links.begin(), links.end(), [&](const auto& link) {
                    return link.destination.value == id.value;
                }))
                throw std::invalid_argument("Unconnected voice output");
        }
        auto compiled = std::move(*probe.graph).compile(spec);
        if (!compiled.supports_realtime_reset())
            throw std::invalid_argument("Voice does not support RT reset");

        auto voice = [dependencies, recipe = std::move(recipe)](
            Graph& graph, const dsp::VoiceGraphPorts& ports) {
            GraphBindings ids;
            ids.audio_inputs = {{"frequency", ports.frequency},
                {"gate", ports.gate}, {"velocity", ports.velocity},
                {"wheel", ports.wheel}, {"bend", ports.bend},
                {"sustain", ports.sustain}};
            ids.audio_outputs = {{"audio", ports.audio},
                                 {"complete", ports.complete}};
            for (std::size_t i = 0; i < recipe.event_inputs.size(); ++i)
                ids.event_inputs.emplace(recipe.event_inputs[i],
                                         ports.parameters.at(i));
            (void)GraphBuilder(*dependencies).populate(graph, recipe, std::move(ids));
        };
        return [voice = std::move(voice), p, buses = std::move(buses)](
            const ModuleConfig&) {
            return std::make_unique<dsp::PolyphonicVoiceNode>(
                voice, p.voices, p.channels, p.channel, p.master_gain,
                p.bend_range, buses, p.smoothing_seconds, voice_mix(p.mix),
                p.steal_seconds, dsp::VoiceOverlapSpec{p.reserve, p.overlap_seconds});
        };
    }

    static void insert_identity(std::set<std::string>& ids,
                                const Identity& identity, const char* context)
    {
        require_key(identity.id, context);
        if (!ids.insert(identity.id).second)
            throw std::invalid_argument(std::string("Duplicate ") + context +
                                        ": " + identity.id);
    }

    static void check_boundary(const SessionDefinition& definition,
                               const BoundaryEndpoint& endpoint, PortKind kind)
    {
        for (const auto& graph : definition.graphs) {
            if (graph.identity.id != endpoint.graph) continue;
            const auto audio = [&](const auto& ports) {
                for (const auto& p : ports)
                    if (p.identity.id == endpoint.port) return true;
                return false;
            };
            const auto events = [&](const auto& ports) {
                for (const auto& p : ports)
                    if (p.id == endpoint.port) return true;
                return false;
            };
            const bool exists = kind == PortKind::audio_input
                ? audio(graph.audio_inputs) : kind == PortKind::audio_output
                ? audio(graph.audio_outputs) : kind == PortKind::event_input
                ? events(graph.event_inputs) : events(graph.event_outputs);
            if (exists) return;
            break;
        }
        throw std::invalid_argument("Unknown or wrong-kind boundary: " +
                                    endpoint.graph + "/" + endpoint.port);
    }

    static void resolve_audio_bindings(const SessionDefinition& definition,
        const std::vector<AudioBinding>& bindings, PortKind kind,
        std::map<std::string, std::size_t>& ids,
        std::vector<GraphBoundaryEndpoint>& endpoints)
    {
        for (const auto& binding : bindings) {
            require_key(binding.identity.id, "audio binding");
            check_boundary(definition, binding.endpoint, kind);
            if (!ids.emplace(binding.identity.id, endpoints.size()).second)
                throw std::invalid_argument("Duplicate audio binding: " +
                                            binding.identity.id);
            endpoints.push_back(binding.endpoint);
        }
    }

    grafite::GraphDefinition resolve_graph(const GraphDefinition& graph,
                                           ResolvedSession& result) const
    {
        grafite::GraphDefinition out;
        std::map<std::string, ResolvedModule> modules;
        for (const auto& module : graph.modules) {
            require_key(module.identity.id, "module");
            if (modules.count(module.identity.id))
                throw std::invalid_argument("Duplicate module: " +
                                            module.identity.id);
            try {
                auto resolved = contracts_.resolve(registry_, module.type,
                    module.contract_version, module.config);
                out.nodes.push_back({module.identity.id, module.type,
                                     resolved.config});
                modules.emplace(module.identity.id, std::move(resolved));
            } catch (const std::invalid_argument& error) {
                throw std::invalid_argument("Module " + module.identity.id +
                                            ": " + error.what());
            }
        }

        const auto audio = [](const auto& boundaries, auto& target) {
            std::set<std::string> ids;
            for (const auto& boundary : boundaries) {
                insert_identity(ids, boundary.identity, "audio boundary");
                if (!boundary.channels)
                    throw std::invalid_argument("Zero audio boundary channels: " +
                                                boundary.identity.id);
                target.push_back({boundary.identity.id, boundary.channels});
            }
            return ids;
        };
        const auto events = [](const auto& boundaries, auto& target) {
            std::set<std::string> ids;
            for (const auto& boundary : boundaries) {
                insert_identity(ids, boundary, "event boundary");
                target.push_back(boundary.id);
            }
            return ids;
        };
        const auto ai = audio(graph.audio_inputs, out.audio_inputs);
        const auto ao = audio(graph.audio_outputs, out.audio_outputs);
        const auto ei = events(graph.event_inputs, out.event_inputs);
        const auto eo = events(graph.event_outputs, out.event_outputs);
        const auto boundary = [](const auto& ids, const std::string& id) {
            if (!ids.count(id))
                throw std::invalid_argument("Unknown graph boundary: " + id);
            return id;
        };
        const auto module = [&](const Endpoint& endpoint) -> const ResolvedModule& {
            const auto found = modules.find(endpoint.module);
            if (found == modules.end())
                throw std::invalid_argument("Unknown module: " + endpoint.module);
            return found->second;
        };
        const auto index = [&](const Endpoint& endpoint, PortKind kind) {
            return module(endpoint).index(kind, endpoint.port);
        };
        const auto audio_source = [&](const Endpoint& ep) {
            return AudioSource{ep.module, {index(ep, PortKind::audio_output)}};
        };
        const auto audio_destination = [&](const Endpoint& ep) {
            return AudioDestination{ep.module, {index(ep, PortKind::audio_input)}};
        };
        const auto event_source = [&](const Endpoint& ep) {
            return EventSource{ep.module, {index(ep, PortKind::event_output)}};
        };
        const auto event_destination = [&](const Endpoint& ep) {
            return EventDestination{ep.module, {index(ep, PortKind::event_input)}};
        };
        for (const auto& link : graph.audio_connections)
            out.audio_connections.push_back(
                {audio_source(link.source), audio_destination(link.destination)});
        for (const auto& link : graph.event_connections)
            out.event_connections.push_back(
                {event_source(link.source), event_destination(link.destination)});
        for (const auto& link : graph.audio_input_connections)
            out.audio_input_connections.push_back(
                {boundary(ai, link.source), audio_destination(link.destination)});
        for (const auto& link : graph.audio_output_connections)
            out.audio_output_connections.push_back(
                {audio_source(link.source), boundary(ao, link.destination)});
        std::map<std::string, event::BoundaryInputCapabilities> capabilities;
        for (const auto& input : ei) capabilities.try_emplace(input);
        for (const auto& link : graph.event_input_connections) {
            out.event_input_connections.push_back(
                {boundary(ei, link.source), event_destination(link.destination)});
            capabilities.at(link.source).include_destination(
                module(link.destination).event_inputs.at(link.destination.port));
        }
        for (const auto& link : graph.event_output_connections)
            out.event_output_connections.push_back(
                {event_source(link.source), boundary(eo, link.destination)});

        const auto expose = [&](const std::string& input, const Endpoint& ep,
                                const ParameterDescriptor& descriptor) {
            (void)boundary(ei, input);
            // Advertise a public control only after verifying the same
            // direct-receiver rule used by GraphBuilder.
            std::size_t count = 0;
            bool matched = false;
            for (const auto& link : graph.event_input_connections) {
                if (link.source != input) continue;
                ++count;
                if (link.destination.module == ep.module &&
                    link.destination.port == ep.port) matched = true;
            }
            if (count != 1 || !matched)
                throw std::invalid_argument(
                    "Parameter exposure requires one direct destination");
            capabilities.at(input).expose_parameter();
            const ParameterAddress address{graph.identity.id, input,
                                           descriptor.key};
            if (!result.parameters.emplace(address, descriptor).second)
                throw std::invalid_argument("Duplicate exposed parameter: " +
                                            input + "/" + descriptor.key);
            for (const auto& definition : graph.modules) {
                if (definition.identity.id != ep.module) continue;
                result.parameter_bindings.emplace(address, ParameterBinding{
                    ep.module, ep.port, definition.type, definition.contract_version,
                    {index(ep, PortKind::event_input)},
                    module(ep).provided_version, module(ep).compatible_since_minor});
                break;
            }
            out.parameters.push_back(
                {input, event_destination(ep), descriptor.id});
        };
        for (const auto& p : graph.parameters)
            expose(p.input, p.destination,
                   module(p.destination).parameter(p.destination.port, p.parameter));
        for (const auto& p : graph.parameter_buses) {
            const auto& m = module(p.destination);
            (void)event_destination(p.destination);
            const auto found = m.parameters.find(p.destination.port);
            if (found == m.parameters.end() || found->second.empty())
                throw std::invalid_argument("Empty parameter bus: " + p.input);
            for (const auto& entry : found->second)
                expose(p.input, p.destination, entry.second);
        }
        for (const auto& [input, capability] : capabilities)
            result.event_inputs.emplace(
                std::make_pair(graph.identity.id, input), capability.resolve());
        return out;
    }

    const ModuleRegistry& registry_;
    const ModuleContracts& contracts_;
    CompositionLimits limits_;
};

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_SESSION_DEFINITION_HPP
