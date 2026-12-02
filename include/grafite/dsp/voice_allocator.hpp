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

#ifndef GRAFITE_DSP_VOICE_ALLOCATOR_HPP
#define GRAFITE_DSP_VOICE_ALLOCATOR_HPP

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

namespace grafite::dsp {

enum class VoicePhase { idle, active, releasing };

struct VoiceAssignment {
    VoicePhase phase = VoicePhase::idle;
    std::uint8_t note = 0;
    std::uint8_t velocity = 0;
    bool pressed = false;
    bool needs_reset = false;
};

struct VoiceAllocationStats {
    std::uint64_t note_ons = 0, rejected_note_ons = 0;
    std::uint64_t note_offs = 0, stale_note_offs = 0, unmatched_note_offs = 0;
    std::uint64_t steals = 0;
    std::size_t peak_active = 0, peak_occupied = 0;
};

/// Musical policy for one MIDI channel, independent of graph execution.
/// Fixed allocation after construction; all mutations belong to one owner.
/// Duplicate notes are independent occurrences, released in FIFO order.
/// Stolen pressed occurrences leave per-note debt before newer live notes.
class VoiceAllocator {
public:
    static constexpr std::size_t max_voices = 128;
    static constexpr std::uint32_t max_pending_per_note = 65535;

    explicit VoiceAllocator(std::size_t capacity)
        : voices_(checked_capacity(capacity)), order_(capacity)
    {
        reset();
    }

    [[nodiscard]] std::size_t size() const noexcept { return voices_.size(); }
    [[nodiscard]] const VoiceAssignment& voice(std::size_t i) const noexcept
    {
        assert(i < size());
        return voices_[i];
    }

    [[nodiscard]] bool sustain() const noexcept { return sustain_; }

    /// Read by the processing owner or while stopped; reset clears counters.
    [[nodiscard]] VoiceAllocationStats stats() const noexcept { return stats_; }

    [[nodiscard]] std::uint64_t pending_stolen_notes() const noexcept
    {
        std::uint64_t count = 0;
        for (auto n : debt_) count += n;
        return count;
    }

    /// New allocation, or nullopt for invalid input / outstanding-note cap.
    /// Idle: lowest slot index; otherwise oldest releasing, then oldest active.
    [[nodiscard]] std::optional<std::size_t> note_on(
        unsigned note, unsigned velocity
    ) noexcept
    {
        if (note >= 128 || velocity == 0 || velocity >= 128) return {};
        auto pending = debt_[note];
        std::size_t active = 0, occupied = 0;
        for (const auto& v : voices_) {
            if (v.pressed && v.note == note) ++pending;
            if (v.phase == VoicePhase::active) ++active;
            if (v.phase != VoicePhase::idle) ++occupied;
        }
        if (pending >= max_pending_per_note) {
            ++stats_.rejected_note_ons;
            return {};
        }

        std::size_t index = size();
        for (std::size_t i = 0; i < size(); ++i) {
            if (voices_[i].phase == VoicePhase::idle) {
                index = i;
                break;
            }
        }
        if (index == size()) {
            for (auto i : order_) {
                if (voices_[i].phase == VoicePhase::releasing) {
                    index = i;
                    break;
                }
            }
        }
        if (index == size()) index = order_.front();
        auto& v = voices_[index];
        ++stats_.note_ons;
        if (v.phase != VoicePhase::idle) ++stats_.steals;
        else ++occupied;
        if (v.phase != VoicePhase::active) ++active;
        stats_.peak_active = std::max(stats_.peak_active, active);
        stats_.peak_occupied = std::max(stats_.peak_occupied, occupied);
        if (v.pressed) ++debt_[v.note];
        v = {VoicePhase::active, static_cast<std::uint8_t>(note),
             static_cast<std::uint8_t>(velocity), true, true};
        // Maintain allocation age without a counter or wraparound.
        const auto it = std::find(order_.begin(), order_.end(), index);
        std::rotate(it, it + 1, order_.end());
        return index;
    }

    /// Release oldest outstanding occurrence, including stolen notes.
    void note_off(unsigned note) noexcept
    {
        if (note >= 128) return;
        ++stats_.note_offs;
        if (debt_[note]) {
            ++stats_.stale_note_offs;
            --debt_[note];
            return;
        }
        for (auto i : order_) {
            auto& v = voices_[i];
            if (v.pressed && v.note == note) {
                v.pressed = false;
                if (!sustain_) v.phase = VoicePhase::releasing;
                return;
            }
        }
        ++stats_.unmatched_note_offs;
    }

    void set_sustain(bool enabled) noexcept
    {
        sustain_ = enabled;
        if (!enabled) release_unpressed();
    }

    /// MIDI CC123: clear physical note history; respect sustain.
    void all_notes_off() noexcept
    {
        debt_.fill(0);
        for (auto& v : voices_) v.pressed = false;
        if (!sustain_) release_unpressed();
    }

    /// MIDI CC120: immediately discard all voices and note history;
    /// retain the current pedal setting.
    void all_sound_off() noexcept
    {
        debt_.fill(0);
        for (auto& v : voices_) v = {};
        for (std::size_t i = 0; i < size(); ++i) order_[i] = i;
    }

    void reset() noexcept
    {
        sustain_ = false;
        all_sound_off();
        stats_ = {};
    }

    /// Synchronous completion of the current assignment only.
    void complete_release(std::size_t i) noexcept
    {
        assert(i < size());
        if (voices_[i].phase == VoicePhase::releasing) voices_[i] = {};
    }

    /// Consume the reset request immediately before rendering an assignment.
    [[nodiscard]] bool take_reset(std::size_t i) noexcept
    {
        assert(i < size());
        const bool requested = voices_[i].needs_reset;
        voices_[i].needs_reset = false;
        return requested;
    }

private:
    static std::size_t checked_capacity(std::size_t capacity)
    {
        if (!capacity || capacity > max_voices) {
            throw std::invalid_argument("Invalid voice capacity");
        }
        return capacity;
    }

    void release_unpressed() noexcept
    {
        for (auto& v : voices_) {
            if (v.phase == VoicePhase::active && !v.pressed) {
                v.phase = VoicePhase::releasing;
            }
        }
    }

    std::vector<VoiceAssignment> voices_;
    std::vector<std::size_t> order_;
    std::array<std::uint32_t, 128> debt_{};
    bool sustain_ = false;
    VoiceAllocationStats stats_{};
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_VOICE_ALLOCATOR_HPP
