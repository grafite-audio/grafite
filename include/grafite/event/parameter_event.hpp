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

#ifndef GRAFITE_EVENT_PARAMETER_EVENT_HPP
#define GRAFITE_EVENT_PARAMETER_EVENT_HPP

#include <cstddef>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>

#include "grafite/control/parameter.hpp"
#include "grafite/event/event.hpp"

namespace grafite::event {

struct ParameterChange {
    ParameterId id;
    double value;
    bool initialize = false;
};

/// Fixed-size scalar parameter update. The payload is a 32-bit ID followed
/// by an IEEE-754 binary64 value, both little-endian. Not an IPC protocol.
/// Invalid IDs/nonfinite values yield an invalid Event; descriptor-specific
/// range validation is performed by the receiving parameter state.
/// Initialization uses an additional byte (1), requesting an immediate
/// value on receivers with smoothing. Ordinary updates remain 12 bytes.
class ParameterEvent {
public:
    static constexpr std::size_t payload_size = 12;
    static_assert(payload_size <= Event::max_payload_size);
    static_assert(sizeof(double) == sizeof(std::uint64_t));
    static_assert(std::numeric_limits<double>::is_iec559);

    [[nodiscard]]
    static Event make(FrameCount offset, ParameterId id, double value) noexcept
    {
        if (id.value == 0 || !std::isfinite(value)) {
            return {};
        }
        Event event;
        event.frame_offset_ = offset;
        event.type_ = EventType::parameter;
        event.payload_size_ = payload_size;

        for (std::size_t i = 0; i < 4; ++i) {
            event.payload_[i] = static_cast<std::byte>(
                (id.value >> (8 * i)) & 0xffU
            );
        }
        // Copy the binary64 representation without requiring std::bit_cast
        // (not available in libstdc++ 10).
        std::uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        for (std::size_t i = 0; i < 8; ++i) {
            event.payload_[4 + i] = static_cast<std::byte>(
                (bits >> (8 * i)) & 0xffU
            );
        }
        return event;
    }

    [[nodiscard]]
    static Event make_initial(FrameCount offset, ParameterId id,
                              double value) noexcept
    {
        auto event = make(offset, id, value);
        if (event.type() == EventType::parameter) {
            event.payload_[payload_size] = std::byte{1};
            event.payload_size_ = payload_size + 1;
        }
        return event;
    }

    [[nodiscard]]
    static std::optional<ParameterChange> decode(const Event& event) noexcept
    {
        if (event.type() != EventType::parameter ||
            (event.payload_size() != payload_size &&
             (event.payload_size() != payload_size + 1 ||
              event.payload()[payload_size] != std::byte{1}))) {
            return std::nullopt;
        }
        std::uint32_t id = 0;
        std::uint64_t bits = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            id |= std::to_integer<std::uint32_t>(event.payload()[i]) << (8 * i);
        }
        for (std::size_t i = 0; i < 8; ++i) {
            bits |= std::to_integer<std::uint64_t>(event.payload()[4 + i])
                << (8 * i);
        }
        double value = 0;
        std::memcpy(&value, &bits, sizeof(value));
        if (id == 0 || !std::isfinite(value)) {
            return std::nullopt;
        }
        return ParameterChange{ParameterId{id}, value,
                               event.payload_size() == payload_size + 1};
    }
};

}  // namespace grafite::event

#endif  // GRAFITE_EVENT_PARAMETER_EVENT_HPP
