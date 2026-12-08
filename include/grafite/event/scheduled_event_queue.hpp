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

#ifndef GRAFITE_EVENT_SCHEDULED_EVENT_QUEUE_HPP
#define GRAFITE_EVENT_SCHEDULED_EVENT_QUEUE_HPP

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

#include "grafite/event/event_buffer.hpp"

namespace grafite::event {

enum class SubmitResult {
    accepted,
    full,
    out_of_order,
    invalid_event
};

struct EventDrainStats {
    std::uint64_t delivered = 0;
    std::uint64_t late = 0;
    std::uint64_t dropped = 0;
};

/// Fixed-capacity SPSC queue for events on an absolute sample timeline.
/// Exactly one producer calls submit(), exactly one consumer calls
/// drain() and discard_pending(). Accepted timestamps are nondecreasing
/// until reset; equal timestamps retain submission order. Event's existing
/// offset is ignored.
/// No allocation, locks or retries in either operation. The consumer
/// processes at most the entries published at the start of drain().
/// Statistics and reset are accessible only with both threads stopped.
class ScheduledEventQueue {
public:
    explicit ScheduledEventQueue(std::size_t capacity)
        : entries_(storage_size(capacity))
    {
        static_assert(std::atomic<std::size_t>::is_always_lock_free,
                      "Event queue requires lock-free index atomics");
    }

    ScheduledEventQueue(const ScheduledEventQueue&) = delete;
    ScheduledEventQueue& operator=(const ScheduledEventQueue&) = delete;

    [[nodiscard]]
    std::size_t capacity() const noexcept
    {
        return entries_.size() - 1;
    }

    /// Producer only. A rejection neither overwrites unread events nor
    /// advances the timestamp watermark. The caller handles rejection.
    [[nodiscard]]
    SubmitResult submit(FrameIndex frame, const Event& event) noexcept
    {
        if (event.type() == EventType::invalid) {
            return SubmitResult::invalid_event;
        }
        if (has_last_ && frame < last_frame_) {
            return SubmitResult::out_of_order;
        }
        const auto write = write_.load(std::memory_order_relaxed);
        const auto next = advance(write);
        if (next == read_.load(std::memory_order_acquire)) {
            return SubmitResult::full;
        }

        entries_[write] = {frame, event};
        last_frame_ = frame;
        has_last_ = true;
        write_.store(next, std::memory_order_release);
        return SubmitResult::accepted;
    }

    /// Producer only, for explicitly serialized event streams.
    /// A changing clock estimate or regressive source time may map before the last
    /// accepted frame. Keep arrival order by using that frame as a floor;
    /// equal-frame events retain submission order. Report the correction
    /// in frames only on success. Strict submit() is unchanged.
    [[nodiscard]]
    SubmitResult submit_at_or_after_previous(
        FrameIndex frame, const Event& event, FrameIndex& adjustment
    ) noexcept
    {
        const auto scheduled = has_last_ && frame < last_frame_
            ? last_frame_ : frame;
        const auto result = submit(scheduled, event);
        adjustment = result == SubmitResult::accepted
            ? scheduled - frame : FrameIndex{0};
        return result;
    }

    /// Consumer only. Clears the destination for a nonzero block, delivers
    /// due events in order, and retains future events (including the end
    /// boundary). Late events are clamped to offset zero and counted,
    /// including late events dropped due to destination capacity.
    /// Excess due events are dropped, never deferred to a different block.
    /// Zero blocks leave both queue and destination untouched.
    void drain(
        FrameIndex start, FrameCount frames, EventBufferView destination
    ) noexcept
    {
        if (frames == 0) {
            return;
        }

        destination.clear();
        auto read = read_.load(std::memory_order_relaxed);
        const auto limit = write_.load(std::memory_order_acquire);
        while (read != limit) {
            const auto& item = entries_[read];
            // Subtraction avoids overflow in start + frames.
            const bool late = item.frame < start;
            if (!late && item.frame - start >= frames) {
                break;
            }
            if (late) {
                ++stats_.late;
            }
            const auto offset = late ? FrameCount{0} :
                static_cast<FrameCount>(item.frame - start);
            if (destination.push(item.event.with_frame_offset(offset))) {
                ++stats_.delivered;
            } else {
                ++stats_.dropped;
            }
            read = advance(read);
        }

        read_.store(read, std::memory_order_release);
    }

    /// Consumer only, at a block boundary. Cancel the published prefix
    /// in O(1), including future events. A producer publication after the
    /// acquired write index survives. Keep the producer-owned timestamp
    /// watermark and delivery/drop counters unchanged. Returns the number
    /// intentionally cancelled; the caller owns cancellation diagnostics.
    [[nodiscard]] std::size_t discard_pending() noexcept
    {
        const auto read = read_.load(std::memory_order_relaxed);
        const auto limit = write_.load(std::memory_order_acquire);
        const auto count = limit >= read ? limit - read :
            entries_.size() - read + limit;
        read_.store(limit, std::memory_order_release);
        return count;
    }

    /// Read only when the producer and consumer are quiescent.
    [[nodiscard]]
    EventDrainStats stats() const noexcept
    {
        return stats_;
    }

    /// Both threads must be stopped. Discard pending events, counters and
    /// the timestamp watermark before restarting the timeline.
    void reset() noexcept
    {
        read_.store(0, std::memory_order_relaxed);
        write_.store(0, std::memory_order_relaxed);
        last_frame_ = 0;
        has_last_ = false;
        stats_ = {};
    }

private:
    struct Entry {
        FrameIndex frame = 0;
        Event event;
    };

    static std::size_t storage_size(std::size_t capacity)
    {
        if (capacity == 0 ||
            capacity == std::numeric_limits<std::size_t>::max()) {
            throw std::invalid_argument("Invalid event queue capacity");
        }
        return capacity + 1;
    }

    [[nodiscard]]
    std::size_t advance(std::size_t index) const noexcept
    {
        return index + 1 == entries_.size() ? 0 : index + 1;
    }

    std::vector<Entry> entries_;
    alignas(64) std::atomic<std::size_t> read_{0};
    alignas(64) std::atomic<std::size_t> write_{0};
    // Producer-owned state; consumer never accesses these fields.
    FrameIndex last_frame_ = 0;
    bool has_last_ = false;
    // Consumer-owned diagnostics.
    alignas(64) EventDrainStats stats_;
};

}  // namespace grafite::event

#endif  // GRAFITE_EVENT_SCHEDULED_EVENT_QUEUE_HPP
