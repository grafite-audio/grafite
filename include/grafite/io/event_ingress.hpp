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

#ifndef GRAFITE_IO_EVENT_INGRESS_HPP
#define GRAFITE_IO_EVENT_INGRESS_HPP

#include <cassert>
#include <memory>
#include <stdexcept>
#include <vector>

#include "grafite/core/engine.hpp"
#include "grafite/core/execution_domain.hpp"
#include "grafite/event/scheduled_event_queue.hpp"
#include "grafite/io/processing_clock.hpp"

namespace grafite::io {

/// Owns one or more scheduled event queues per selected external input.
/// The bound Engine or ExecutionDomain must outlive this object and remain
/// stationary. Set up bindings before starting either thread. Each queue
/// has one producer; all queues share the audio consumer. Producer code
/// must not access the engine/domain timeline concurrently.
/// On each nonzero block the consumer clears ALL graph event inputs,
/// drains bound queues (ordered merge for explicit additional sources)
/// and then the driver processes the same block.
/// Do not mix direct buffer writes with this ingress. No graph lookup,
/// allocation or locking in prepare_block(). An adapter may borrow this
/// object; keep it alive and stationary until the adapter stops.
class EventIngress {
public:
    explicit EventIngress(Engine& engine) noexcept : engine_(&engine) {}
    explicit EventIngress(ExecutionDomain& domain) noexcept : domain_(&domain) {}

    EventIngress(const EventIngress&) = delete;
    EventIngress& operator=(const EventIngress&) = delete;

    /// Setup-only. Returned queue reference is stable until destruction.
    [[nodiscard]]
    event::ScheduledEventQueue& add_input(
        GraphEventInputId id, std::size_t capacity
    )
    {
        if (!engine_) {
            throw std::invalid_argument("Ingress is not bound to an Engine");
        }
        return bind({primary_domain_graph_id, id},
                    engine_->event_input_buffer(id), capacity);
    }

    [[nodiscard]]
    event::ScheduledEventQueue& add_input(
        DomainEventInputAddress address, std::size_t capacity
    )
    {
        if (!domain_) {
            throw std::invalid_argument("Ingress is not bound to a domain");
        }
        return bind(address, domain_->qualified_event_input_buffer(address),
                    capacity);
    }

    /// Setup-only: add a distinct producer to an existing input binding.
    /// Registration order is the equal-frame merge priority (first wins).
    /// add_input still rejects duplicates to catch accidental aliasing.
    [[nodiscard]] event::ScheduledEventQueue& add_source(
        GraphEventInputId id, std::size_t capacity)
    {
        if (!engine_) throw std::invalid_argument("Ingress is not bound to an Engine");
        return append_source({primary_domain_graph_id, id}, capacity);
    }

    [[nodiscard]] event::ScheduledEventQueue& add_source(
        DomainEventInputAddress address, std::size_t capacity)
    {
        if (!domain_) throw std::invalid_argument("Ingress is not bound to a domain");
        return append_source(address, capacity);
    }

    [[nodiscard]]
    bool matches(const Engine& engine) const noexcept
    {
        return engine_ == &engine;
    }

    [[nodiscard]]
    bool matches(const ExecutionDomain& domain) const noexcept
    {
        return domain_ == &domain;
    }

    /// Setup-only opt-in. The borrowed clock has exactly one publisher:
    /// this ingress. It must remain alive until both threads have stopped.
    /// Clock rate must match the DSP timeline, not a capture device rate.
    void attach_clock(ProcessingClock& clock)
    {
        const auto rate = engine_ ? engine_->spec().sample_rate :
            domain_->spec().sample_rate;
        if (clock_ || clock.sample_rate() != rate) {
            throw std::invalid_argument("Invalid event ingress clock binding");
        }
        clock_ = &clock;
    }

    /// Consumer only. Publish the first frame of an entire render request
    /// once, even when the renderer must split it into smaller DSP blocks.
    /// A caller must pair begin/end around nonzero processing; no nesting.
    void begin_render_batch(std::optional<HostTime> time) noexcept
    {
        assert(!batch_active_);
        batch_active_ = true;
        if (clock_) {
            clock_->publish(time ? *time : monotonic_now(), frame_position());
        }
    }

    void end_render_batch() noexcept
    {
        assert(batch_active_);
        batch_active_ = false;
    }

    /// Consumer only; sample the monotonic clock only when opted in.
    /// The timestamp describes entry into DSP ingress, not DAC playback.
    void prepare_block(FrameCount frames) noexcept
    {
        if (frames == 0) {
            return;
        }
        prepare_block(frames, clock_ && !batch_active_
            ? monotonic_now() : HostTime{0});
    }

    /// Consumer only. Explicit timestamp for deterministic drivers/tests
    /// or native drivers with a consistently defined shared timebase.
    /// Must denote the start of this processing block, not a future
    /// presentation time. While inside a render batch the batch anchor
    /// is retained and the supplied per-block time is ignored.
    void prepare_block(FrameCount frames, HostTime time) noexcept
    {
        if (frames == 0) {
            return;
        }
        const auto start = frame_position();
        if (clock_ && !batch_active_) {
            clock_->publish(time, start);
        }
        clear_inputs();
        for (auto& binding : bindings_) {
            event::ScheduledEventQueue::drain_merged(
                binding.queues, start, frames, binding.destination);
        }
    }

    /// Both threads stopped. Pair with Engine/domain reset if restarting
    /// the timeline. Does not itself reset DSP state or frame position.
    void reset() noexcept
    {
        for (auto& binding : bindings_) {
            for (auto& queue : binding.queues) queue->reset();
        }
        clear_inputs();
        batch_active_ = false;
        if (clock_) {
            clock_->reset();
        }
    }

private:
    [[nodiscard]] FrameIndex frame_position() const noexcept
    {
        return engine_ ? engine_->frame_position() : domain_->frame_position();
    }

    struct Binding {
        DomainEventInputAddress address;
        event::EventBufferView destination;
        std::vector<std::unique_ptr<event::ScheduledEventQueue>> queues;
    };

    event::ScheduledEventQueue& bind(
        DomainEventInputAddress address, event::EventBufferView destination,
        std::size_t capacity
    )
    {
        for (const auto& binding : bindings_) {
            if (binding.address.graph.value == address.graph.value &&
                binding.address.port.value == address.port.value) {
                throw std::invalid_argument("Duplicate event ingress binding");
            }
        }
        auto queue = std::make_unique<event::ScheduledEventQueue>(capacity);
        auto& reference = *queue;
        Binding binding{address, destination, {}};
        binding.queues.push_back(std::move(queue));
        bindings_.push_back(std::move(binding));
        return reference;
    }

    event::ScheduledEventQueue& append_source(
        DomainEventInputAddress address, std::size_t capacity)
    {
        for (auto& binding : bindings_) {
            if (binding.address.graph.value != address.graph.value ||
                binding.address.port.value != address.port.value) continue;
            if (binding.queues.size() >= event::ScheduledEventQueue::max_merged_sources)
                throw std::invalid_argument("Too many event ingress sources");
            auto queue = std::make_unique<event::ScheduledEventQueue>(capacity);
            auto& reference = *queue;
            binding.queues.push_back(std::move(queue));
            return reference;
        }
        throw std::invalid_argument("Additional source requires an existing event input");
    }

    void clear_inputs() noexcept
    {
        if (engine_) {
            engine_->clear_event_inputs();
        } else {
            domain_->clear_event_inputs();
        }
    }

    ProcessingClock* clock_ = nullptr;
    bool batch_active_ = false;
    Engine* engine_ = nullptr;
    ExecutionDomain* domain_ = nullptr;
    std::vector<Binding> bindings_;
};

}  // namespace grafite::io

#endif  // GRAFITE_IO_EVENT_INGRESS_HPP
