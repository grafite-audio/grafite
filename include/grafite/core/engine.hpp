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

#ifndef GRAFITE_CORE_ENGINE_HPP
#define GRAFITE_CORE_ENGINE_HPP

#include <utility>

#include "grafite/core/execution_domain.hpp"

namespace grafite {

/// Drives execution of a compiled processing graph.
///
/// Engine is the public execution facade. It owns one ExecutionDomain,
/// which owns the compiled graph and authoritative sample timeline.
/// External drivers supply the block size and invoke process().
///
/// Real-time execution contract:
/// - Construct the Engine and resolve external audio buffer views before
///   starting the audio callback.
/// - For each block, clear external inputs (unless every sample will be
///   written), fill the first frames samples of each input channel, call
///   process(frames), and read the first frames output samples.
/// - frames must be in [0, spec().max_block_size]. A zero-frame call does
///   not advance the timeline or modify processing buffers.
/// - Cached buffer views remain valid across processing and reset, as well
///   as moves that transfer their owning graph. They become invalid when
///   that graph's storage is destroyed or replaced.
/// - Do not call reset(), move or destroy the Engine, or modify its graph
///   concurrently with processing. The caller must serialize access.
/// - Buffer lookup methods may throw and must not run in the callback.
///   clear_audio_inputs() and process() perform no dynamic allocations or
///   structural lookups. Nodes must independently obey real-time rules.
///
/// Graph compilation and replacement are intentionally outside the initial
/// Engine contract. This keeps the real-time execution layer independent
/// from graph construction and backend-specific lifecycle management.
class Engine {
public:
    explicit Engine(CompiledGraph graph) noexcept
        : domain_(std::move(graph))
    {
    }

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    Engine(Engine&&) noexcept = default;
    Engine& operator=(Engine&&) noexcept = default;

    /// Returns the processing specification of the active graph.
    [[nodiscard]]
    const ProcessSpec& spec() const noexcept
    {
        return domain_.spec();
    }

    /// Returns the absolute frame position of the next processing block.
    [[nodiscard]]
    FrameIndex frame_position() const noexcept
    {
        return domain_.frame_position();
    }

    /// Returns the active compiled graph for read-only inspection.
    [[nodiscard]]
    const CompiledGraph& graph() const noexcept
    {
        return domain_.graph();
    }

    /// Returns a writable view of a preallocated external audio input.
    ///
    /// Resolve the identifier during setup, outside the audio callback.
    /// The view refers to graph-owned storage and remains valid across
    /// process() calls while the Engine owns that storage. Clear inputs
    /// before filling each block; only the first frames samples of each
    /// channel are consumed by process(frames).
    /// Throws std::invalid_argument for an unknown input identifier.
    [[nodiscard]]
    AudioBufferView audio_input_buffer(GraphAudioInputId id)
    {
        return domain_.audio_input_buffer(id);
    }

    /// Returns a read-only view of a graph audio output.
    ///
    /// Resolve the identifier during setup, outside the audio callback.
    /// The view refers to graph-owned storage and remains valid across
    /// process() calls while the Engine owns that storage. Only the first
    /// frames samples of each channel contain the current block's output
    /// after process(frames).
    /// Throws std::invalid_argument for an unknown output identifier.
    [[nodiscard]]
    ConstAudioBufferView audio_output_buffer(
        GraphAudioOutputId id
    ) const
    {
        return domain_.audio_output_buffer(id);
    }

    /// Resolve external event bindings at setup. Buffer access must be
    /// serialized with processing; use EventIngress for asynchronous input.
    [[nodiscard]]
    event::EventBufferView event_input_buffer(GraphEventInputId id)
    {
        return domain_.event_input_buffer(id);
    }

    /// Cache the buffer reference, then obtain a fresh view each block.
    [[nodiscard]]
    const event::EventBuffer& event_output_buffer(GraphEventOutputId id) const
    {
        return domain_.event_output_buffer(id);
    }

    /// Clear event inputs before filling each nonzero block.
    void clear_event_inputs() noexcept
    {
        domain_.clear_event_inputs();
    }

    /// Clears external input samples for the next processing block.
    ///
    /// Call before filling external inputs for each block. Unwritten
    /// samples remain silent. frames must not exceed spec().max_block_size.
    /// This method does not allocate memory.
    void clear_audio_inputs(FrameCount frames) noexcept
    {
        domain_.clear_audio_inputs(frames);
    }

    /// Processes one block and advances the absolute frame position.
    ///
    /// frames must not exceed the maximum block size of the compiled graph.
    /// Zero and oversized blocks leave the timeline and buffers unchanged.
    ///
    /// This method performs no dynamic memory allocation.
    void process(FrameCount frames) noexcept
    {
        domain_.process(frames);
    }

    /// Resets node processing state and restarts the timeline from zero.
    ///
    /// This method is not assumed to be real-time safe.
    void reset() noexcept
    {
        domain_.reset();
    }

private:
    ExecutionDomain domain_;
};

}  // namespace grafite

#endif  // GRAFITE_CORE_ENGINE_HPP