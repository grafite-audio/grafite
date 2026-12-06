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

#ifndef GRAFITE_CONTROL_LATEST_SNAPSHOT_HPP
#define GRAFITE_CONTROL_LATEST_SNAPSHOT_HPP

#include <array>
#include <atomic>
#include <cstdint>

namespace grafite {

/// Latest-value SPSC triple buffer. Construct all payload storage off-thread.
/// Exactly one producer owns write_buffer()/publish(); exactly one consumer
/// owns read(). No thread may retain a write reference after publish or a
/// read reference after its next read. Dropping intermediate states is
/// intentional. Destruction requires both owners to be quiescent.
/// Payloads must not alias mutable storage in another buffer.
template <typename T>
class LatestSnapshot {
public:
    explicit LatestSnapshot(const T& initial)
        : buffers_{initial, initial, initial} {}

    LatestSnapshot(const LatestSnapshot&) = delete;
    LatestSnapshot& operator=(const LatestSnapshot&) = delete;

    [[nodiscard]] T& write_buffer() noexcept { return buffers_[back_]; }

    void publish() noexcept
    {
        back_ = middle_.exchange(back_ | dirty, std::memory_order_acq_rel)
                & index_mask;
    }

    /// The reference is stable until the next consumer read, including
    /// while the producer publishes arbitrarily many newer snapshots.
    [[nodiscard]] const T& read() noexcept
    {
        if (middle_.load(std::memory_order_acquire) & dirty) {
            front_ = middle_.exchange(front_, std::memory_order_acq_rel)
                     & index_mask;
        }
        return buffers_[front_];
    }

private:
    static constexpr std::uint32_t dirty = 4, index_mask = 3;
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free,
                  "LatestSnapshot requires lock-free 32-bit atomics");

    std::array<T, 3> buffers_;
    // Ownership: one private front, one private back, one atomic middle.
    // The dirty bit belongs to the middle index, not a separate atomic.
    std::atomic<std::uint32_t> middle_{1};
    std::uint32_t back_ = 2;
    std::uint32_t front_ = 0;
};

}  // namespace grafite

#endif  // GRAFITE_CONTROL_LATEST_SNAPSHOT_HPP
