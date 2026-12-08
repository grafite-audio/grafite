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

#ifndef GRAFITE_CORE_COMPOSITE_NODE_HPP
#define GRAFITE_CORE_COMPOSITE_NODE_HPP

#include <algorithm>
#include <cassert>
#include <functional>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/core/graph.hpp"

namespace grafite {

/// Encapsulates a fresh, independently owned graph as an ordinary node.
///
/// The copyable factory is called on the control side at construction (to
/// discover the immutable boundary schema) and at every prepare() (to
/// construct a fresh child graph). It must return a nonnull, independently
/// owned Graph with the same names, channel counts and declaration order
/// within each typed port direction. Numeric child IDs may differ.
/// Captured configuration must remain valid for the lifetime of the node.
/// Factories must terminate; recursive factory construction is unsupported.
///
/// prepare() compiles the child with the full parent specification and
/// resolves all buffer bindings before replacing the old prepared state.
/// process() requires a prepared node and a matching ProcessContext.
/// It performs bounded boundary copies, then runs the child on the parent's
/// timeline within the same block. No additional block delay, allocation,
/// structural lookup or independent execution thread is introduced.
/// As with other nodes, serialize setup/reset/destruction with processing.
class CompositeNode final : public Node {
public:
    using GraphFactory = std::function<std::unique_ptr<Graph>()>;

    explicit CompositeNode(GraphFactory factory)
        : factory_(std::move(factory))
    {
        if (!factory_) {
            throw std::invalid_argument("Composite graph factory is empty");
        }

        const auto graph = make_graph();
        audio_schema_ = ordered_ports(graph->audio_ports());
        event_schema_ = ordered_ports(graph->event_ports());
        parameter_schema_ = parameter_schema(*graph);
        midi_schema_ = midi_schema(*graph);

        for (const auto& port : audio_schema_) {
            if (port.direction == GraphPortDirection::input) {
                (void)add_audio_input(port.channels);
            } else {
                (void)add_audio_output(port.channels);
            }
        }

        for (const auto& port : event_schema_) {
            if (port.direction == GraphPortDirection::input) {
                (void)add_event_input();
            } else {
                (void)add_event_output();
            }
        }
    }

    /// Only explicitly exposed child parameters are public.
    [[nodiscard]]
    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index
    ) const noexcept override
    {
        if (index.value >= parameter_schema_.size()) {
            return {};
        }
        return parameter_schema_[index.value];
    }

    [[nodiscard]] event::InputCapabilities event_input_capabilities(
        EventInputIndex index
    ) const noexcept override
    {
        auto result = Node::event_input_capabilities(index);
        result.midi = index.value < midi_schema_.size() && midi_schema_[index.value];
        return result;
    }

    /// Authoritative target only for a single direct, schema-compatible
    /// child receiver. Processing owner or stopped inspection only.
    [[nodiscard]] std::optional<double> parameter_target(
        EventInputIndex index, ParameterId id) const noexcept override
    {
        if (!prepared_) return std::nullopt;
        for (const auto& route : prepared_->routes) {
            if (route.input.value != index.value || route.id != id) continue;
            return route.receiver->parameter_target(route.port, id);
        }
        return std::nullopt;
    }

    /// Rebuilds the child from its factory; successful preparation resets
    /// child state. A failed rebuild leaves the previous runtime intact.
    void prepare(const ProcessSpec& spec) override
    {
        auto graph = make_graph();
        validate_schema(*graph);

        auto routes = target_routes(*graph);
        auto next = std::make_unique<Prepared>(
            std::move(*graph).compile(spec), std::move(routes)
        );
        prepared_.swap(next);
    }

    /// Processes the valid region of all parent buses. Event order and
    /// block-relative offsets are unchanged. Only matching contexts with
    /// the prepared event capacity and frame cap are supported.
    void process(const ProcessContext& context) noexcept override
    {
        const auto frames = context.frames();
        if (frames == 0) {
            return;
        }

        assert(prepared_);
        auto& state = *prepared_;
        assert(frames <= state.graph.spec().max_block_size);
        assert(context.audio_input_count() == state.audio_inputs.size());
        assert(context.audio_output_count() == state.audio_outputs.size());
        assert(context.event_input_count() == state.event_inputs.size());
        assert(context.event_output_count() == state.event_outputs.size());

        for (std::size_t i = 0; i < state.audio_inputs.size(); ++i) {
            copy_audio(
                context.audio_input(AudioInputIndex{i}),
                state.audio_inputs[i], frames
            );
        }

        for (std::size_t i = 0; i < state.event_inputs.size(); ++i) {
            copy_events(
                context.event_input(EventInputIndex{i}),
                state.event_inputs[i]
            );
        }

        state.graph.process(frames, context.frame_position());

        for (std::size_t i = 0; i < state.audio_outputs.size(); ++i) {
            copy_audio(
                state.audio_outputs[i],
                context.audio_output(AudioOutputIndex{i}), frames
            );
        }

        for (std::size_t i = 0; i < state.event_outputs.size(); ++i) {
            copy_events(
                state.event_outputs[i]->view(),
                context.event_output(EventOutputIndex{i})
            );
        }
    }

    /// A prepared composite is reset-safe only if every child opts in.
    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override
    {
        return prepared_ && prepared_->graph.supports_realtime_reset();
    }

    /// Resets the prepared child without rebuilding it.
    void reset() noexcept override
    {
        if (prepared_) {
            prepared_->graph.reset();
        }
    }

private:
    struct TargetRoute {
        EventInputIndex input;
        ParameterId id;
        NodeId node;
        EventInputIndex port;
        const Node* receiver = nullptr;
    };

    static std::vector<TargetRoute> target_routes(const Graph& graph)
    {
        std::vector<TargetRoute> routes;
        std::size_t input = 0;
        for (const auto& port : graph.event_ports()) {
            if (port.direction != GraphPortDirection::input) continue;
            const auto index = EventInputIndex{input++};
            const GraphEventInputConnection* direct = nullptr;
            std::size_t count = 0;
            for (const auto& link : graph.event_input_connections()) {
                if (link.source.value == port.id) {
                    direct = &link;
                    ++count;
                }
            }
            if (count != 1) continue;
            const auto* node = graph.node(direct->destination.node_id);
            if (!node) continue;
            std::size_t local = 0;
            while (node->has_port(EventInputIndex{local}) &&
                   node->port_id(EventInputIndex{local}) !=
                       direct->destination.port_id) ++local;
            const auto child_port = EventInputIndex{local};
            if (!node->has_port(child_port)) continue;
            const auto schema = node->parameter_descriptors(child_port);
            for (const auto& entry : graph.parameters()) {
                if (entry.input.value != port.id) continue;
                if (std::find(schema.begin(), schema.end(), entry.descriptor)
                    != schema.end())
                    routes.push_back({index, entry.descriptor.id,
                                      node->id(), child_port});
            }
        }
        return routes;
    }

    struct Prepared {
        Prepared(CompiledGraph child, std::vector<TargetRoute> bindings)
            : graph(std::move(child)), routes(std::move(bindings))
        {
            for (auto& route : routes) {
                for (std::size_t n = 0; n < graph.node_count(); ++n) {
                    const auto& node = graph.node(n);
                    if (node.id() == route.node) {
                        route.receiver = &node;
                        break;
                    }
                }
                if (!route.receiver)
                    throw std::invalid_argument("Unresolved composite target");
            }
            for (const auto& port : graph.audio_ports()) {
                if (port.direction == GraphPortDirection::input) {
                    audio_inputs.push_back(graph.audio_input_buffer(
                        GraphAudioInputId{port.id}
                    ));
                } else {
                    audio_outputs.push_back(graph.audio_output_buffer(
                        GraphAudioOutputId{port.id}
                    ));
                }
            }

            for (const auto& port : graph.event_ports()) {
                if (port.direction == GraphPortDirection::input) {
                    event_inputs.push_back(graph.event_input_buffer(
                        GraphEventInputId{port.id}
                    ));
                } else {
                    event_outputs.push_back(&graph.event_output_buffer(
                        GraphEventOutputId{port.id}
                    ));
                }
            }
        }

        CompiledGraph graph;
        std::vector<TargetRoute> routes;
        std::vector<AudioBufferView> audio_inputs;
        std::vector<ConstAudioBufferView> audio_outputs;
        std::vector<event::EventBufferView> event_inputs;
        std::vector<const event::EventBuffer*> event_outputs;
    };

    [[nodiscard]]
    std::unique_ptr<Graph> make_graph() const
    {
        auto graph = factory_();
        if (!graph) {
            throw std::invalid_argument("Composite graph factory returned null");
        }
        return graph;
    }

    // Normalize cross-direction declaration order, retaining the relative
    // order within each direction. This matches the typed Node indices.
    template <typename PortType>
    [[nodiscard]]
    static std::vector<PortType> ordered_ports(
        const std::vector<PortType>& ports
    )
    {
        std::vector<PortType> ordered;
        ordered.reserve(ports.size());
        for (const auto direction : {
                 GraphPortDirection::input, GraphPortDirection::output
             }) {
            for (const auto& port : ports) {
                if (port.direction == direction) {
                    ordered.push_back(port);
                }
            }
        }
        return ordered;
    }

    // Map graph-local event IDs to the typed input order of the composite.
    static std::vector<std::vector<ParameterDescriptor>> parameter_schema(
        const Graph& graph
    )
    {
        std::vector<std::vector<ParameterDescriptor>> schema;
        for (const auto& port : graph.event_ports()) {
            if (port.direction != GraphPortDirection::input) {
                continue;
            }
            schema.emplace_back();
            for (const auto& entry : graph.parameters()) {
                if (entry.input.value == port.id) {
                    schema.back().push_back(entry.descriptor);
                }
            }
        }
        return schema;
    }

    static std::vector<bool> midi_schema(const Graph& graph)
    {
        std::vector<bool> schema;
        for (const auto& port : graph.event_ports())
            if (port.direction == GraphPortDirection::input)
                schema.push_back(graph.event_input_capabilities(
                    GraphEventInputId{port.id}).midi);
        return schema;
    }

    void validate_schema(const Graph& graph) const
    {
        const auto audio = ordered_ports(graph.audio_ports());
        const auto events = ordered_ports(graph.event_ports());
        if (midi_schema(graph) != midi_schema_) {
            throw std::invalid_argument("Composite event capabilities changed");
        }
        if (parameter_schema(graph) != parameter_schema_) {
            throw std::invalid_argument("Composite parameter schema changed");
        }
        if (audio.size() != audio_schema_.size() ||
            events.size() != event_schema_.size()) {
            throw std::invalid_argument("Composite port schema changed");
        }

        for (std::size_t i = 0; i < audio.size(); ++i) {
            if (audio[i].direction != audio_schema_[i].direction ||
                audio[i].name != audio_schema_[i].name ||
                audio[i].channels != audio_schema_[i].channels) {
                throw std::invalid_argument("Composite audio schema changed");
            }
        }

        for (std::size_t i = 0; i < events.size(); ++i) {
            if (events[i].direction != event_schema_[i].direction ||
                events[i].name != event_schema_[i].name) {
                throw std::invalid_argument("Composite event schema changed");
            }
        }
    }

    static void copy_audio(
        ConstAudioBufferView source, AudioBufferView destination,
        FrameCount frames
    ) noexcept
    {
        assert(source.channels() == destination.channels());
        assert(source.frames() >= frames && destination.frames() >= frames);
        for (ChannelCount ch = 0; ch < destination.channels(); ++ch) {
            std::copy_n(source.channel(ch), frames, destination.channel(ch));
        }
    }

    static void copy_events(
        event::ConstEventBufferView source,
        event::EventBufferView destination
    ) noexcept
    {
        assert(source.size() <= destination.capacity());
        destination.clear();
        for (std::size_t i = 0; i < source.size(); ++i) {
            const bool pushed = destination.push(source[i]);
            assert(pushed);
            (void)pushed;
        }
    }

    GraphFactory factory_;
    std::vector<GraphAudioPort> audio_schema_;
    std::vector<GraphEventPort> event_schema_;
    std::vector<std::vector<ParameterDescriptor>> parameter_schema_;
    std::vector<bool> midi_schema_;
    std::unique_ptr<Prepared> prepared_;
};

}  // namespace grafite

#endif  // GRAFITE_CORE_COMPOSITE_NODE_HPP
