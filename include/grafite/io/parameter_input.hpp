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

#ifndef GRAFITE_IO_PARAMETER_INPUT_HPP
#define GRAFITE_IO_PARAMETER_INPUT_HPP

#include <algorithm>
#include <span>
#include <vector>

#include "grafite/control/parameter.hpp"
#include "grafite/event/parameter_event.hpp"
#include "grafite/event/scheduled_event_queue.hpp"
#include "grafite/io/processing_clock.hpp"

namespace grafite::io {

enum class ParameterSubmitResult {
    accepted, unknown_id, out_of_range, clock_unavailable,
    timestamp_out_of_range, full, out_of_order
};

/// Application-side producer for one parameter event input. Owns an
/// immutable schema copy; queue and clock must outlive the adapter.
/// The queue must have one serialized producer owner; if another
/// adapter shares it, both must run on that same owner. Construction is
/// off the processing thread.
/// Accepted means queued, not yet applied; inspect published state for
/// the authoritative target and stopped queue diagnostics for delivery.
class ParameterInput {
public:
    ParameterInput(std::span<const ParameterDescriptor> schema,
                   const ProcessingClock& clock,
                   event::ScheduledEventQueue& queue, FrameIndex lead_frames,
                   std::uint64_t max_distance_ns = 1000000000ULL)
        : schema_(schema.begin(), schema.end()), clock_(clock), queue_(queue),
          lead_(lead_frames), max_distance_(max_distance_ns) {}

    [[nodiscard]] ParameterSubmitResult submit_frame(
        FrameIndex frame, ParameterId id, double target) noexcept
    {
        const auto valid = validate(id, target);
        if (valid != ParameterSubmitResult::accepted) return valid;
        return translate(queue_.submit(frame,
            event::ParameterEvent::make(0, id, target)));
    }

    /// Strict timestamp mapping, without silently changing event order.
    [[nodiscard]] ParameterSubmitResult submit(
        HostTime time, ParameterId id, double target) noexcept
    {
        const auto valid = validate(id, target);
        if (valid != ParameterSubmitResult::accepted) return valid;
        const auto anchor = clock_.snapshot();
        if (!anchor) return ParameterSubmitResult::clock_unavailable;
        const auto frame = clock_.map(*anchor, time, lead_, max_distance_);
        if (!frame) return ParameterSubmitResult::timestamp_out_of_range;
        return translate(queue_.submit(*frame,
            event::ParameterEvent::make(0, id, target)));
    }

    /// Explicit arrival-order mapping for interactive controls. Corrections
    /// are reported in frames; the caller owns rejection/retry policy.
    [[nodiscard]] ParameterSubmitResult submit_arrival(
        HostTime time, ParameterId id, double target,
        FrameIndex& adjustment) noexcept
    {
        adjustment = 0;
        const auto valid = validate(id, target);
        if (valid != ParameterSubmitResult::accepted) return valid;
        const auto anchor = clock_.snapshot();
        if (!anchor) return ParameterSubmitResult::clock_unavailable;
        const auto frame = clock_.map(*anchor, time, lead_, max_distance_);
        if (!frame) return ParameterSubmitResult::timestamp_out_of_range;
        return translate(queue_.submit_at_or_after_previous(*frame,
            event::ParameterEvent::make(0, id, target), adjustment));
    }

private:
    ParameterSubmitResult validate(ParameterId id, double value) const noexcept
    {
        const auto d = std::find_if(schema_.begin(), schema_.end(),
            [id](const auto& item) { return item.id == id; });
        if (d == schema_.end()) return ParameterSubmitResult::unknown_id;
        return d->accepts(value) ? ParameterSubmitResult::accepted
                                : ParameterSubmitResult::out_of_range;
    }

    static ParameterSubmitResult translate(event::SubmitResult result) noexcept
    {
        switch (result) {
        case event::SubmitResult::accepted: return ParameterSubmitResult::accepted;
        case event::SubmitResult::full: return ParameterSubmitResult::full;
        case event::SubmitResult::out_of_order: return ParameterSubmitResult::out_of_order;
        case event::SubmitResult::invalid_event: return ParameterSubmitResult::out_of_range;
        }
        return ParameterSubmitResult::out_of_range;
    }

    const std::vector<ParameterDescriptor> schema_;
    const ProcessingClock& clock_;
    event::ScheduledEventQueue& queue_;
    FrameIndex lead_;
    std::uint64_t max_distance_;
};

}  // namespace grafite::io

#endif  // GRAFITE_IO_PARAMETER_INPUT_HPP
