// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "session_control_types.hpp"
#include "grafite/session/module_contract.hpp"

namespace grafite::daemon {

/// Run-scoped, bounded ledger, called by the serialized control owner only.
/// Does not own processing resources or authenticate clients. Stream IDs
/// never recur within the run. All record storage is allocated at setup.
class CommandLedger {
public:
    static constexpr RetryLimits limits{32, 64, 128, 120000000000ULL};

    // The optional seed is a test seam for ID exhaustion.
    explicit CommandLedger(std::uint64_t last_issued = 0)
        : streams_(limits.active_streams), last_issued_(last_issued) {}

    CommandLedger(const CommandLedger&) = delete;
    CommandLedger& operator=(const CommandLedger&) = delete;

    [[nodiscard]] ControlResult<StreamRegistration> open(std::int64_t now)
    {
        expire(now);
        if (last_issued_ == std::numeric_limits<std::uint64_t>::max())
            return ControlError::stream_id_exhausted;
        for (auto& s : streams_) {
            if (s.id) continue;
            s.id = ++last_issued_;
            s.last = 0;
            s.last_activity = now;
            s.faulted = false;
            return StreamRegistration{s.id};
        }
        return ControlError::stream_limit;
    }

    [[nodiscard]] ControlResult<bool> close(std::uint64_t id, std::int64_t now)
    {
        expire(now);
        auto* s = find(id);
        if (!s) return ControlError::unknown_stream;
        release(*s);
        return true;
    }

    /// The callback is invoked at most once for an admitted sequence.
    /// No allocations, serialization or throwing record assignments after
    /// the callback. A surprising exception is recorded as indeterminate
    /// and faults the stream; the sequence can never be executed again.
    template<class Admit>
    [[nodiscard]] ControlResult<SequencedReceipt> submit(
        std::uint64_t id, std::uint64_t sequence, const Command& command,
        std::int64_t now, Admit&& admit)
    {
        expire(now);
        auto* s = find(id);
        if (!s) return ControlError::unknown_stream;
        if (!sequence) return ControlError::invalid_sequence;
        const auto canonical = canonicalize(command);
        if (!canonical) return ControlError::malformed_command;

        auto& record = s->records[(sequence - 1) % limits.retained_outcomes];
        if (sequence <= s->last) {
            if (s->last - sequence >= limits.retained_outcomes)
                return ControlError::outcome_expired;
            if (record.sequence != sequence)
                return ControlError::outcome_expired; // fail closed
            if (record.command != *canonical)
                return ControlError::sequence_conflict;
            touch(*s, now);
            return SequencedReceipt{id, sequence, true, record.outcome};
        }

        // Subtraction is safe here; no increment of a maximum sequence.
        if (sequence - s->last != 1) return ControlError::sequence_gap;
        if (s->faulted) return ControlError::stream_faulted;

        // Reserve/initialize the ring slot and consume the sequence before
        // any side effect. Even an unexpected exception cannot reopen it.
        record.command = *canonical;
        record.sequence = sequence;
        record.outcome = ControlError::admission_indeterminate;
        s->last = sequence;
        touch(*s, now);
        try {
            record.outcome = admit();
        } catch (...) {
            s->faulted = true;
        }
        return SequencedReceipt{id, sequence, false, record.outcome};
    }

private:
    // Store typed canonical fields, not hashes or JSON bytes. Exact key
    // comparison is case-sensitive; the grammar excludes embedded NUL.
    using Key = std::array<char, limits.max_key_bytes + 1>;
    struct CanonicalCommand {
        std::size_t kind = 0;
        std::array<Key, 3> keys{};
        std::uint64_t epoch = 0;
        std::optional<std::uint64_t> frame;
        double value = 0;
        std::array<std::uint8_t, 3> bytes{};
        std::size_t size = 0;
        bool muted = false;
        bool operator==(const CanonicalCommand&) const = default;
    };

    static bool key(Key& target, std::string_view value) noexcept
    {
        if (value.size() > limits.max_key_bytes || !session::valid_key(value))
            return false;
        std::copy(value.begin(), value.end(), target.begin());
        return true;
    }

    static std::optional<CanonicalCommand> canonicalize(const Command& command)
    {
        if (command.valueless_by_exception()) return std::nullopt;
        CanonicalCommand result;
        result.kind = command.index();
        const bool valid = std::visit([&](const auto& c) {
            using C = std::decay_t<decltype(c)>;
            if constexpr (std::is_same_v<C, ParameterCommand>) {
                if (!std::isfinite(c.value)) return false;
                result.value = c.value == 0 ? 0.0 : c.value;
                result.epoch = c.schedule.clock_epoch;
                result.frame = c.schedule.frame;
                return key(result.keys[0], c.address.graph) &&
                       key(result.keys[1], c.address.input) &&
                       key(result.keys[2], c.address.key);
            } else if constexpr (std::is_same_v<C, MidiCommand>) {
                if (!c.size || c.size > c.bytes.size()) return false;
                result.epoch = c.schedule.clock_epoch;
                result.frame = c.schedule.frame;
                result.size = c.size;
                std::copy_n(c.bytes.begin(), c.size, result.bytes.begin());
                return key(result.keys[0], c.queue);
            } else if constexpr (std::is_same_v<C, MuteCommand>) {
                result.muted = c.muted;
                return true;
            } else if constexpr (std::is_same_v<C, PanicCommand>) {
                return key(result.keys[0], c.graph) && key(result.keys[1], c.module);
            } else {
                static_assert(std::is_same_v<C, CancelCommand>);
                return key(result.keys[0], c.queue);
            }
        }, command);
        if (!valid) return std::nullopt;
        return result;
    }

    struct Record {
        std::uint64_t sequence = 0;
        CanonicalCommand command{};
        AdmissionOutcome outcome{ControlError::admission_indeterminate};
    };

    struct Stream {
        std::uint64_t id = 0, last = 0;
        std::int64_t last_activity = 0;
        bool faulted = false;
        std::array<Record, limits.retained_outcomes> records{};
    };

    static_assert(std::is_nothrow_copy_assignable_v<CanonicalCommand>);
    static_assert(std::is_nothrow_copy_assignable_v<AdmissionOutcome>);
    static_assert(std::is_nothrow_move_assignable_v<AdmissionOutcome>);
    static_assert(std::is_nothrow_copy_constructible_v<AdmissionOutcome>);

    static void touch(Stream& s, std::int64_t now) noexcept
    { s.last_activity = std::max(s.last_activity, now); }

    static void release(Stream& s) noexcept
    {
        // Old slots are unreachable after invalidating the never-reused ID.
        // On reuse, the new sequence watermark and record tags guard them.
        s.id = 0;
        s.last = 0;
        s.faulted = false;
    }

    void expire(std::int64_t now) noexcept
    {
        for (auto& s : streams_) {
            if (!s.id || now < s.last_activity) continue;
            const auto elapsed = static_cast<std::uint64_t>(now) -
                                 static_cast<std::uint64_t>(s.last_activity);
            if (elapsed >= limits.idle_timeout_ns) release(s);
        }
    }

    Stream* find(std::uint64_t id) noexcept
    {
        if (!id) return nullptr;
        for (auto& s : streams_)
            if (s.id == id) return &s;
        return nullptr;
    }

    std::vector<Stream> streams_;
    std::uint64_t last_issued_;
};

} // namespace grafite::daemon
