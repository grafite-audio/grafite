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

#ifndef GRAFITE_IO_PROCESSING_CLOCK_HPP
#define GRAFITE_IO_PROCESSING_CLOCK_HPP

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>

#include "grafite/core/types.hpp"

namespace grafite::io {

/// Nanoseconds on a common monotonic clock, not a wall-clock timestamp.
using HostTime = std::int64_t;

/// Process-local steady-clock epoch. Native timestamp adapters must convert
/// into this timebase (or consistently supply another shared timebase).
[[nodiscard]]
inline HostTime monotonic_now() noexcept
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()
    ).count();
}

struct ProcessingClockAnchor {
    HostTime host_time;
    FrameIndex frame;
};

/// One audio writer, one or more readers. Publishes a coherent pair of
/// monotonic time and absolute DSP frame with lock-free atomic fields.
/// No writer retry or reader spin; a reader may fail if publication overlaps.
/// This is a processing-time observation, NOT a hardware presentation clock.
/// The owner must remain alive and stationary. Reset only while quiescent.
/// Sequence wrap (2^63 publications) is outside the supported lifetime.
class ProcessingClock {
public:
    explicit ProcessingClock(double sample_rate)
        : sample_rate_(sample_rate)
    {
        static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
        static_assert(std::atomic<HostTime>::is_always_lock_free);
        if (!std::isfinite(sample_rate) || sample_rate <= 0.0) {
            throw std::invalid_argument("Invalid processing clock rate");
        }
    }

    ProcessingClock(const ProcessingClock&) = delete;
    ProcessingClock& operator=(const ProcessingClock&) = delete;

    [[nodiscard]]
    double sample_rate() const noexcept { return sample_rate_; }

    /// Audio writer only. All fields are sequentially consistent so the
    /// sequence check also orders the independent payload atomics.
    void publish(HostTime time, FrameIndex frame) noexcept
    {
        const auto seq = sequence_.load(std::memory_order_relaxed);
        sequence_.store(seq + 1, std::memory_order_seq_cst);
        host_time_.store(time, std::memory_order_seq_cst);
        frame_.store(frame, std::memory_order_seq_cst);
        sequence_.store(seq + 2, std::memory_order_seq_cst);
    }

    /// Reader only. No observation before first publication or while the
    /// writer overlaps this attempt. Caller may retry outside the audio path.
    [[nodiscard]]
    std::optional<ProcessingClockAnchor> snapshot() const noexcept
    {
        const auto before = sequence_.load(std::memory_order_seq_cst);
        if (before == 0 || (before & 1U) != 0) {
            return std::nullopt;
        }
        const ProcessingClockAnchor result{
            host_time_.load(std::memory_order_seq_cst),
            frame_.load(std::memory_order_seq_cst)
        };
        if (sequence_.load(std::memory_order_seq_cst) != before) {
            return std::nullopt;
        }
        return result;
    }

    /// Quiescent only. No valid snapshot until the next publication.
    void reset() noexcept
    {
        sequence_.store(0, std::memory_order_seq_cst);
    }

    /// Nominal-rate mapping using a coherent observation. Round to the
    /// nearest sample, then add a deliberate scheduling lead. Reject
    /// excessive extrapolation and unrepresentable frame positions.
    /// No assumption that the resulting event has not already become late.
    [[nodiscard]]
    std::optional<FrameIndex> map(
        ProcessingClockAnchor anchor, HostTime time,
        FrameIndex lead_frames,
        std::uint64_t max_distance_ns = 1000000000ULL
    ) const noexcept
    {
        const bool earlier = time < anchor.host_time;
        // Unsigned subtraction represents the exact magnitude even when
        // the signed timestamps straddle zero or the signed extremes.
        const auto lhs = static_cast<std::uint64_t>(time);
        const auto rhs = static_cast<std::uint64_t>(anchor.host_time);
        const auto distance = earlier ? rhs - lhs : lhs - rhs;
        if (distance > max_distance_ns) {
            return std::nullopt;
        }

        const long double rounded = std::round(
            static_cast<long double>(distance) *
            static_cast<long double>(sample_rate_) / 1000000000.0L
        );
        // Compare with 2^64, not a floating representation of UINT64_MAX
        // (which may round upward on targets with binary64 long double).
        if (!std::isfinite(rounded) || rounded >= std::ldexp(1.0L, 64)) {
            return std::nullopt;
        }
        const auto delta = static_cast<FrameIndex>(rounded);
        constexpr auto max_frame = std::numeric_limits<FrameIndex>::max();

        if (earlier && delta > lead_frames) {
            const auto back = delta - lead_frames;
            if (back > anchor.frame) {
                return std::nullopt;
            }
            return anchor.frame - back;
        }

        FrameIndex forward = lead_frames;
        if (earlier) {
            forward -= delta;
        } else {
            if (delta > max_frame - forward) {
                return std::nullopt;
            }
            forward += delta;
        }
        if (forward > max_frame - anchor.frame) {
            return std::nullopt;
        }
        return anchor.frame + forward;
    }

private:
    const double sample_rate_;
    alignas(64) std::atomic<std::uint64_t> sequence_{0};
    std::atomic<HostTime> host_time_{0};
    std::atomic<FrameIndex> frame_{0};
};

}  // namespace grafite::io

#endif  // GRAFITE_IO_PROCESSING_CLOCK_HPP
