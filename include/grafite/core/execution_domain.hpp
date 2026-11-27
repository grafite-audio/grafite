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

#include <cassert>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/core/compiled_graph.hpp"
#include "grafite/core/domain_io.hpp"
#include "grafite/core/types.hpp"

namespace grafite {

/// Executes independent compiled graphs on a shared sample timeline.
///
/// Graph membership is fixed at construction. All graphs share the sample
/// rate and maximum block size; event capacities may differ. Graphs run
/// serially in registration order. External drivers supply the block size
/// and invoke process(). The domain creates no threads or inter-graph
/// connections.
///
/// Real-time execution contract:
/// - Construct the domain and resolve external audio buffer views before
///   starting the audio callback.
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

    /// Resolves a qualified writable input view at setup.
    /// Throws std::invalid_argument for an unknown graph or port.
    [[nodiscard]]
    AudioBufferView qualified_audio_input_buffer(
        DomainAudioInputAddress address
    )
    {
        const auto index = graph_index(address.graph);
        auto& member = index == 0 ? graph_ : additional_graphs_[index - 1];
        return member.audio_input_buffer(address.port);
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
    /// Throws std::invalid_argument for an unknown input identifier.
    [[nodiscard]]
    AudioBufferView audio_input_buffer(GraphAudioInputId id)
    {
        return graph_.audio_input_buffer(id);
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

    /// Clears all member graphs' external inputs for the next block.
    ///
    /// Call before filling external inputs for each block. Unwritten
    /// samples remain silent. frames must not exceed spec().max_block_size.
    /// This method does not allocate memory.
    void clear_audio_inputs(FrameCount frames) noexcept
    {
        graph_.clear_audio_inputs(frames);
        for (auto& member : additional_graphs_) {
            member.clear_audio_inputs(frames);
        }
    }

    /// Processes all graphs with the same block start, then advances once.
    ///
    /// frames must not exceed the maximum block size of the compiled graph.
    /// A zero-frame block is ignored and does not advance the timeline.
    ///
    /// This method performs no dynamic memory allocation.
    void process(FrameCount frames) noexcept
    {
        assert(frames <= graph_.spec().max_block_size);

        if (frames == 0) {
            return;
        }

        graph_.process(
            frames,
            frame_position_
        );

        for (auto& member : additional_graphs_) {
            member.process(frames, frame_position_);
        }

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
        frame_position_ = 0;
    }

private:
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
    FrameIndex frame_position_ = 0;
};

}  // namespace grafite

#endif  // GRAFITE_CORE_EXECUTION_DOMAIN_HPP