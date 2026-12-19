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

#ifndef GRAFITE_CONTROL_PARAMETER_HPP
#define GRAFITE_CONTROL_PARAMETER_HPP

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace grafite {

/// Stable identifier local to a parameter event input; zero is invalid.
struct ParameterId {
    std::uint32_t value = 0;
    bool operator==(const ParameterId&) const noexcept = default;
};

/// A stable numeric choice and symbolic key, scoped to one parameter.
struct ParameterChoice {
    std::int32_t value;
    std::string key;

    bool operator==(const ParameterChoice&) const = default;
};

inline constexpr std::size_t max_parameter_choices = 32;
inline constexpr std::size_t max_parameter_choice_key = 64;

/// Immutable once published as part of a node/graph interface.
/// Numeric values are expressed in the declared unit, not normalized.
struct ParameterDescriptor {
    ParameterId id;
    std::string key;
    std::string label;
    std::string unit;
    double minimum = 0.0;
    double maximum = 1.0;
    double default_value = 0.0;
    // Empty for continuous controls. Otherwise strictly ascending values.
    std::vector<ParameterChoice> choices{};

    bool operator==(const ParameterDescriptor&) const = default;

    [[nodiscard]] bool discrete() const noexcept { return !choices.empty(); }

    [[nodiscard]]
    bool accepts(double value) const noexcept
    {
        if (!(std::isfinite(value) && value >= minimum && value <= maximum))
            return false;
        if (!discrete()) return true;
        for (const auto& choice : choices)
            if (value == choice.value) return true;
        return false;
    }
};

/// Setup-only validation of a choice's portable symbolic identity.
inline bool valid_parameter_choice_key(const std::string& key) noexcept
{
    const auto alpha = [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    };
    if (key.empty() || key.size() > max_parameter_choice_key ||
        (!alpha(key.front()) && key.front() != '_')) return false;
    for (char c : key)
        if (!alpha(c) && !(c >= '0' && c <= '9') &&
            c != '_' && c != '-' && c != '.') return false;
    return true;
}

/// Setup only. Keys are stable machine-readable identifiers; the label
/// is presentation metadata. Empty units are allowed for unitless values.
inline void validate_parameter_descriptor(const ParameterDescriptor& d)
{
    if (d.id.value == 0 || d.key.empty() || d.label.empty() ||
        !std::isfinite(d.minimum) || !std::isfinite(d.maximum) ||
        d.minimum >= d.maximum || !d.accepts(d.default_value)) {
        throw std::invalid_argument("Invalid parameter descriptor");
    }
    if (!d.discrete()) return;
    if (d.choices.size() < 2 || d.choices.size() > max_parameter_choices ||
        d.minimum != d.choices.front().value ||
        d.maximum != d.choices.back().value) {
        throw std::invalid_argument("Invalid discrete parameter bounds");
    }
    for (std::size_t i = 0; i < d.choices.size(); ++i) {
        const auto& choice = d.choices[i];
        if (!valid_parameter_choice_key(choice.key) ||
            (i && d.choices[i - 1].value >= choice.value))
            throw std::invalid_argument("Invalid discrete parameter choice");
        for (std::size_t j = 0; j < i; ++j)
            if (d.choices[j].key == choice.key)
                throw std::invalid_argument("Duplicate parameter choice key");
    }
}

}  // namespace grafite

#endif  // GRAFITE_CONTROL_PARAMETER_HPP
