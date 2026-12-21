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

#ifndef GRAFITE_CORE_EXECUTION_DOMAIN_HPP
#define GRAFITE_CORE_EXECUTION_DOMAIN_HPP

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

#include "grafite/control/parameter.hpp"
#include "grafite/core/compiled_graph.hpp"
#include "grafite/core/detail/domain_plan_compiler.hpp"
#include "grafite/core/domain_io.hpp"
#include "grafite/core/types.hpp"

namespace grafite {

/// Executes compiled graphs on a shared sample timeline.
///
/// Membership and optional instantaneous/delayed audio routes are fixed
/// at construction. Only instantaneous routes constrain topological order.
/// All graphs share sample rate and maximum block size; event capacities
/// may differ. Connected graphs execute in compiled topological order,
/// otherwise in registration order. The domain creates no threads.
/// Routed inputs sum their internal sources at unity gain and are not
/// external inputs. Accumulation order is instantaneous first, then delayed,
/// each in source graph and port ID order. Delayed histories are initialized
/// to silence, read before traversal and written only after all graphs.
///
/// Real-time execution contract:
/// - Construct the domain and resolve external audio buffer views before
///   starting the audio callback. Do not write to routed inputs, even via
///   views cached before transferring graph ownership.
/// - For each block, clear external inputs (unless every sample will be
///   written), fill the first frames samples of each input channel, call
///   process(frames), and read the first frames output samples.
/// - frames must be in [0, spec().max_block_size]. A zero-frame call does
///   not advance the timeline or modify processing buffers.
/// - Cached buffer views remain valid across processing and reset, as well
///   as moves that transfer their owning graph. They become invalid when
///   that graph's storage is destroyed or replaced.
/// - Do not reset, move, destroy or inspect mutable runtime state of the
///   domain concurrently with processing. The caller serializes access.
/// - Buffer lookup methods may throw and must not run in the callback.
///   clear_audio_inputs() and process() perform no dynamic allocations or
///   structural lookups. Nodes must independently obey real-time rules.
///
/// Graph compilation and replacement are intentionally outside the initial
/// domain contract. This keeps the real-time execution layer independent
/// from graph construction and backend-specific lifecycle management.
class ExecutionDomain {
public:
    explicit ExecutionDomain(CompiledGraph graph) noexcept
        : graph_(std::move(graph))
    {
    }

    /// Transfers a primary graph and zero or more additional graphs.
    ///
    /// Throws std::invalid_argument if sample rates or maximum block sizes
    /// differ. Ownership is transferred at setup, including on failure.
    ExecutionDomain(
        CompiledGraph primary,
        std::vector<CompiledGraph> additional
    )
        : graph_(std::move(primary)),
          additional_graphs_(std::move(additional))
    {
        for (const auto& member : additional_graphs_) {
            if (member.spec().sample_rate != graph_.spec().sample_rate ||
                member.spec().max_block_size !=
                    graph_.spec().max_block_size) {
                throw std::invalid_argument(
                    "Incompatible execution domain graph specification"
                );
            }
        }
    }

    /// Constructs a fixed domain with validated same-block audio routes.
    /// The descriptors are consumed during setup, not retained by reference.
    /// Throws for incompatible graphs, invalid routes or cyclic topology.
    /// Graph ownership transfers even if construction fails.
    ExecutionDomain(
        CompiledGraph primary,
        std::vector<CompiledGraph> additional,
        std::span<const DomainAudioConnection> connections
    )
        : ExecutionDomain(std::move(primary), std::move(additional),
                          connections, {})
    {}

    /// Adds explicitly delayed graph-boundary routes. Each delay is fixed,
    /// at least max_block_size frames; same-graph delayed routes are valid.
    /// Duplicate endpoint pairs (including across route kinds) reject.
    /// All instantaneous dependencies remain a DAG. No graph sub-blocking,
    /// gain, saturation, interpolation or automatic delay is introduced.
    ExecutionDomain(
        CompiledGraph primary,
        std::vector<CompiledGraph> additional,
        std::span<const DomainAudioConnection> connections,
        std::span<const DomainDelayedAudioConnection> delayed
    )
        : ExecutionDomain(std::move(primary), std::move(additional))
    {
        if (connections.empty() && delayed.empty()) return;
        const auto lookup = [this](DomainGraphId id) -> const CompiledGraph& {
            return graph(id);
        };
        const auto order = detail::compile_domain_order(
            graph_count(), lookup, connections
        );
        detail::validate_delayed_domain_connections(
            lookup, spec().max_block_size, connections, delayed
        );

        struct Route {
            DomainAudioOutputAddress source;
            DomainAudioInputAddress destination;
            FrameCount delay;
        };
        std::vector<Route> sorted;
        // The zero delay sentinel is internal only; public delayed routes
        // were validated above. Preserve existing instantaneous reduction.
        for (const auto& route : connections)
            sorted.push_back({route.source, route.destination, 0});
        for (const auto& route : delayed)
            sorted.push_back({route.source, route.destination, route.delay_frames});
        const auto key = [](const Route& route) {
            return std::tuple{
                route.destination.graph.value,
                route.destination.port.value,
                route.delay != 0,
                route.source.graph.value,
                route.source.port.value
            };
        };
        std::sort(sorted.begin(), sorted.end(),
            [&key](const auto& a, const auto& b) { return key(a) < key(b); });

        delayed_.reserve(delayed.size());
        runtime_plan_.reserve(order.size());
        for (const auto id : order) {
            const auto index = graph_index(id);
            RuntimeStep step{index, {}};
            for (const auto& route : sorted) {
                if (route.destination.graph.value != id.value) continue;
                const bool accumulate = !step.inputs.empty() &&
                    step.inputs.back().port.value == route.destination.port.value;
                auto source = qualified_audio_output_buffer(route.source);
                if (route.delay) {
                    delayed_.emplace_back(source, route.delay, spec().max_block_size);
                    source = delayed_.back().scratch.view();
                }
                step.inputs.push_back(AudioTransfer{
                    route.destination.port, source,
                    graph_at(index).audio_input_buffer(route.destination.port),
                    accumulate
                });
            }
            runtime_plan_.push_back(std::move(step));
        }
    }

    ExecutionDomain(const ExecutionDomain&) = delete;
    ExecutionDomain& operator=(const ExecutionDomain&) = delete;

    ExecutionDomain(ExecutionDomain&&) noexcept = default;
    ExecutionDomain& operator=(ExecutionDomain&&) noexcept = default;

    /// Returns the primary graph specification, including its event capacity.
    [[nodiscard]]
    const ProcessSpec& spec() const noexcept
    {
        return graph_.spec();
    }

    /// Returns the absolute frame position of the next processing block.
    [[nodiscard]]
    FrameIndex frame_position() const noexcept
    {
        return frame_position_;
    }

    /// Returns the primary compiled graph for read-only inspection.
    [[nodiscard]]
    const CompiledGraph& graph() const noexcept
    {
        return graph_;
    }

    /// Returns the number of registered graphs, including the primary.
    [[nodiscard]]
    std::size_t graph_count() const noexcept
    {
        return 1 + additional_graphs_.size();
    }

    /// Returns a member graph by domain-local identifier (setup only).
    /// Throws std::invalid_argument for an unknown identifier.
    [[nodiscard]]
    const CompiledGraph& graph(DomainGraphId id) const
    {
        const auto index = graph_index(id);
        return index == 0 ? graph_ : additional_graphs_[index - 1];
    }

    /// Narrow, borrowed emergency operation for a prepared node. Bind
    /// before processing. The stationary domain must outlive the handle.
    /// No access to mutable node state or structural mutation is exposed.
    class EmergencyTarget {
    public:
        void apply() const noexcept { node_->emergency_all_sound_off(); }
    private:
        friend class ExecutionDomain;
        explicit EmergencyTarget(Node& node) noexcept : node_(&node) {}
        Node* node_;
    };

    [[nodiscard]] std::optional<EmergencyTarget> bind_emergency_target(
        DomainGraphId graph, NodeId node)
    {
        auto& compiled = graph_at(graph_index(graph));
        for (std::size_t i = 0; i < compiled.node_count(); ++i) {
            auto& candidate = compiled.node(i);
            if (candidate.id() != node) continue;
            if (!candidate.supports_emergency_all_sound_off())
                return std::nullopt;
            return EmergencyTarget(candidate);
        }
        throw std::invalid_argument("Unknown runtime node");
    }

    /// Borrowed, read-only prepared parameter target. Bind once during
    /// setup; read only on the processing owner between blocks or while
    /// quiescent. No mutable Node access; no name or graph lookup on read.
    class ParameterTarget {
    public:
        [[nodiscard]] std::optional<double> read() const noexcept
        {
            const auto value = node_->parameter_target(input_, id_);
            if (!value || !std::isfinite(*value) ||
                *value < minimum_ || *value > maximum_) return std::nullopt;
            if (!choice_count_) return value;
            for (std::size_t i = 0; i < choice_count_; ++i)
                if (*value == choices_[i]) return value;
            return std::nullopt;
        }

    private:
        friend class ExecutionDomain;
        ParameterTarget(const Node& node, EventInputIndex input,
                        const ParameterDescriptor& descriptor) noexcept
            : node_(&node), input_(input), id_(descriptor.id),
              minimum_(descriptor.minimum), maximum_(descriptor.maximum)
        {
            // Descriptor validated by bind_parameter_target before copying.
            for (const auto& choice : descriptor.choices)
                choices_[choice_count_++] = choice.value;
        }
        const Node* node_;
        EventInputIndex input_;
        ParameterId id_;
        double minimum_, maximum_;
        std::array<std::int32_t, max_parameter_choices> choices_{};
        std::size_t choice_count_ = 0;
    };

    [[nodiscard]] ParameterTarget bind_parameter_target(
        DomainGraphId graph_id, NodeId node, EventInputIndex input,
        ParameterId parameter) const
    {
        const auto& compiled = graph(graph_id);
        for (std::size_t i = 0; i < compiled.node_count(); ++i) {
            const auto& candidate = compiled.node(i);
            if (candidate.id() != node) continue;
            const auto descriptors = candidate.parameter_descriptors(input);
            for (const auto& descriptor : descriptors)
                if (descriptor.id == parameter) {
                    validate_parameter_descriptor(descriptor);
                    return ParameterTarget(candidate, input, descriptor);
                }
            throw std::invalid_argument("Unknown runtime parameter");
        }
        throw std::invalid_argument("Unknown runtime node");
    }

    /// Resolves a qualified writable input view at setup.
    /// Throws std::invalid_argument for an unknown graph or port, or a
    /// routed input (which is exclusively supplied by the domain).
    [[nodiscard]]
    AudioBufferView qualified_audio_input_buffer(
        DomainAudioInputAddress address
    )
    {
        const auto index = graph_index(address.graph);
        if (is_routed_input(index, address.port)) {
            throw std::invalid_argument("Domain audio input is routed");
        }
        return graph_at(index).audio_input_buffer(address.port);
    }

    /// Resolves a qualified read-only output view at setup.
    /// Throws std::invalid_argument for an unknown graph or port.
    [[nodiscard]]
    ConstAudioBufferView qualified_audio_output_buffer(
        DomainAudioOutputAddress address
    ) const
    {
        return graph(address.graph).audio_output_buffer(address.port);
    }

    /// Returns a writable view of a preallocated primary graph input.
    ///
    /// Resolve the identifier during setup, outside the audio callback.
    /// The view refers to graph-owned storage and remains valid across
    /// process() calls while the ExecutionDomain owns that storage. Clear inputs
    /// before filling each block; only the first frames samples of each
    /// channel are consumed by process(frames).
    /// Throws std::invalid_argument for an unknown or routed input.
    [[nodiscard]]
    AudioBufferView audio_input_buffer(GraphAudioInputId id)
    {
        return qualified_audio_input_buffer({primary_domain_graph_id, id});
    }

    /// Returns a read-only view of a primary graph audio output.
    ///
    /// Resolve the identifier during setup, outside the audio callback.
    /// The view refers to graph-owned storage and remains valid across
    /// process() calls while the ExecutionDomain owns that storage. Only the first
    /// frames samples of each channel contain the current block's output
    /// after process(frames).
    /// Throws std::invalid_argument for an unknown output identifier.
    [[nodiscard]]
    ConstAudioBufferView audio_output_buffer(
        GraphAudioOutputId id
    ) const
    {
        return graph_.audio_output_buffer(id);
    }

    /// Resolve event bindings during setup; use only on the processing
    /// thread (or while stopped). Event routes between graphs are not
    /// implemented: all graph event inputs are external.
    [[nodiscard]]
    event::EventBufferView qualified_event_input_buffer(
        DomainEventInputAddress address
    )
    {
        return graph_at(graph_index(address.graph)).event_input_buffer(
            address.port
        );
    }

    /// Cache the buffer reference at setup, not its size-snapshot view.
    [[nodiscard]]
    const event::EventBuffer& qualified_event_output_buffer(
        DomainEventOutputAddress address
    ) const
    {
        return graph(address.graph).event_output_buffer(address.port);
    }

    [[nodiscard]]
    event::EventBufferView event_input_buffer(GraphEventInputId id)
    {
        return qualified_event_input_buffer({primary_domain_graph_id, id});
    }

    [[nodiscard]]
    const event::EventBuffer& event_output_buffer(GraphEventOutputId id) const
    {
        return qualified_event_output_buffer({primary_domain_graph_id, id});
    }

    /// Clear event inputs before supplying each nonzero block.
    /// process() deliberately does not clear supplied events.
    void clear_event_inputs() noexcept
    {
        graph_.clear_event_inputs();
        for (auto& member : additional_graphs_) {
            member.clear_event_inputs();
        }
    }

    /// Clears all member graphs' external inputs for the next block.
    ///
    /// Call before filling external inputs for each block. Unwritten
    /// samples remain silent. frames must not exceed spec().max_block_size.
    /// This method does not allocate memory.
    void clear_audio_inputs(FrameCount frames) noexcept
    {
        if (!frames || frames > graph_.spec().max_block_size) return;
        graph_.clear_audio_inputs(frames);
        for (auto& member : additional_graphs_) {
            member.clear_audio_inputs(frames);
        }
    }

    /// Processes all graphs with the same block start, then advances once.
    ///
    /// frames must not exceed the maximum block size of the compiled graph.
    /// Zero and oversized blocks leave the timeline and buffers unchanged.
    ///
    /// This method performs no dynamic memory allocation.
    void process(FrameCount frames) noexcept
    {
        if (frames > graph_.spec().max_block_size) return;

        if (frames == 0) {
            return;
        }

        for (auto& route : delayed_) route.read(frames);

        if (runtime_plan_.empty()) {
            graph_.process(frames, frame_position_);
            for (auto& member : additional_graphs_) {
                member.process(frames, frame_position_);
            }
        } else {
            for (const auto& step : runtime_plan_) {
                for (const auto& transfer : step.inputs) {
                    for (ChannelCount ch = 0;
                         ch < transfer.source.channels(); ++ch) {
                        const auto* src = transfer.source.channel(ch);
                        auto* dst = transfer.destination.channel(ch);
                        if (transfer.accumulate) {
                            for (FrameCount i = 0; i < frames; ++i) {
                                dst[i] += src[i];
                            }
                        } else {
                            std::copy_n(src, frames, dst);
                        }
                    }
                }
                graph_at(step.graph_index).process(
                    frames, frame_position_
                );
            }
        }

        // All graph outputs are now complete. Histories have not been
        // written during traversal, including when source == destination graph.
        for (auto& route : delayed_) route.write(frames);
        frame_position_ += frames;
    }

    /// Resets node processing state and restarts the timeline from zero.
    ///
    /// This method is not assumed to be real-time safe.
    void reset() noexcept
    {
        graph_.reset();
        for (auto& member : additional_graphs_) {
            member.reset();
        }
        for (auto& route : delayed_) route.reset();
        frame_position_ = 0;
    }

private:
    /// Ring position is the next old sample to read and then replace.
    /// The prepared delay >= max_block guarantees that read and write
    /// spans never require current-block samples, even across ring wrap.
    struct DelayedTransfer {
        ConstAudioBufferView source;
        AudioBuffer history, scratch;
        FrameCount position = 0;

        DelayedTransfer(ConstAudioBufferView src, FrameCount delay, FrameCount block)
            : source(src), history(src.channels(), delay),
              scratch(src.channels(), block) {}

        void read(FrameCount frames) noexcept
        {
            const auto first = std::min(frames, history.frames() - position);
            for (ChannelCount ch = 0; ch < source.channels(); ++ch) {
                std::copy_n(history.channel(ch) + position, first, scratch.channel(ch));
                std::copy_n(history.channel(ch), frames - first, scratch.channel(ch) + first);
            }
        }

        void write(FrameCount frames) noexcept
        {
            const auto first = std::min(frames, history.frames() - position);
            for (ChannelCount ch = 0; ch < source.channels(); ++ch) {
                std::copy_n(source.channel(ch), first, history.channel(ch) + position);
                std::copy_n(source.channel(ch) + first, frames - first, history.channel(ch));
            }
            position = (position + frames) % history.frames();
        }

        void reset() noexcept
        {
            history.clear();
            scratch.clear();
            position = 0;
        }
    };

    struct AudioTransfer {
        GraphAudioInputId port;
        ConstAudioBufferView source;
        AudioBufferView destination;
        bool accumulate;
    };

    struct RuntimeStep {
        std::size_t graph_index;
        std::vector<AudioTransfer> inputs;
    };

    /// Access by a prevalidated registration index, including on the RT path.
    [[nodiscard]]
    CompiledGraph& graph_at(std::size_t index) noexcept
    {
        return index == 0 ? graph_ : additional_graphs_[index - 1];
    }

    /// Setup-only check; routed input views must not be handed to drivers.
    [[nodiscard]]
    bool is_routed_input(
        std::size_t index,
        GraphAudioInputId port
    ) const noexcept
    {
        for (const auto& step : runtime_plan_) {
            if (step.graph_index == index) {
                for (const auto& transfer : step.inputs) {
                    if (transfer.port.value == port.value) {
                        return true;
                    }
                }
                return false;
            }
        }
        return false;
    }

    /// Resolves a domain-local ID to a registration index (setup only).
    [[nodiscard]]
    std::size_t graph_index(DomainGraphId id) const
    {
        if (id.value == 0 || id.value > graph_count()) {
            throw std::invalid_argument("Unknown execution domain graph");
        }
        return static_cast<std::size_t>(id.value - 1);
    }

    CompiledGraph graph_;
    std::vector<CompiledGraph> additional_graphs_;
    std::vector<DelayedTransfer> delayed_;
    std::vector<RuntimeStep> runtime_plan_;
    FrameIndex frame_position_ = 0;
};

}  // namespace grafite

#endif  // GRAFITE_CORE_EXECUTION_DOMAIN_HPP
