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

#ifndef GRAFITE_CONTROL_PARAMETER_BANK_HPP
#define GRAFITE_CONTROL_PARAMETER_BANK_HPP

#include <cassert>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "grafite/control/parameter.hpp"
#include "grafite/event/parameter_event.hpp"

namespace grafite {

enum class ParameterUpdate {
    applied,
    not_parameter,
    invalid,
    unknown_id,
    out_of_range
};

/// Owns descriptors and mutable scalar values for one event input.
/// Construction validates and allocates; apply() and reset() do not.
/// The processing thread owns mutable values; read/write/reset must not
/// race processing. A bank does not schedule events or smooth values.
class ParameterBank {
public:
    explicit ParameterBank(std::vector<ParameterDescriptor> descriptors)
        : descriptors_(std::move(descriptors))
    {
        values_.reserve(descriptors_.size());
        for (std::size_t i = 0; i < descriptors_.size(); ++i) {
            const auto& d = descriptors_[i];
            validate_parameter_descriptor(d);
            for (std::size_t j = 0; j < i; ++j) {
                if (descriptors_[j].id == d.id ||
                    descriptors_[j].key == d.key) {
                    throw std::invalid_argument("Duplicate parameter");
                }
            }
            values_.push_back(d.default_value);
        }
    }

    [[nodiscard]]
    std::span<const ParameterDescriptor> descriptors() const noexcept
    {
        return descriptors_;
    }

    /// Dense storage index, NOT the stable ParameterId.
    [[nodiscard]]
    double value(std::size_t index) const noexcept
    {
        assert(index < values_.size());
        return values_[index];
    }

    /// Processing owner or quiescent inspection only.
    [[nodiscard]] std::optional<double> target(ParameterId id) const noexcept
    {
        for (std::size_t i = 0; i < descriptors_.size(); ++i)
            if (descriptors_[i].id == id) return values_[i];
        return std::nullopt;
    }

    /// Apply at the event's sample offset, as determined by the node.
    /// No implicit clipping. Rejected updates leave state unchanged.
    [[nodiscard]]
    ParameterUpdate apply(const event::Event& event) noexcept
    {
        if (event.type() != event::EventType::parameter) {
            return ParameterUpdate::not_parameter;
        }
        const auto change = event::ParameterEvent::decode(event);
        if (!change) {
            return ParameterUpdate::invalid;
        }
        for (std::size_t i = 0; i < descriptors_.size(); ++i) {
            const auto& d = descriptors_[i];
            if (d.id == change->id) {
                if (!d.accepts(change->value)) {
                    return ParameterUpdate::out_of_range;
                }
                values_[i] = change->value;
                return ParameterUpdate::applied;
            }
        }
        return ParameterUpdate::unknown_id;
    }

    void reset() noexcept
    {
        for (std::size_t i = 0; i < descriptors_.size(); ++i) {
            values_[i] = descriptors_[i].default_value;
        }
    }

private:
    std::vector<ParameterDescriptor> descriptors_;
    std::vector<double> values_;
};

}  // namespace grafite

#endif  // GRAFITE_CONTROL_PARAMETER_BANK_HPP
