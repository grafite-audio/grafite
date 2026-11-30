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
#include <cstdint>
#include <stdexcept>
#include <string>

namespace grafite {

/// Stable identifier local to a parameter event input; zero is invalid.
struct ParameterId {
    std::uint32_t value = 0;
    bool operator==(const ParameterId&) const noexcept = default;
};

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

    bool operator==(const ParameterDescriptor&) const = default;

    [[nodiscard]]
    bool accepts(double value) const noexcept
    {
        return std::isfinite(value) && value >= minimum && value <= maximum;
    }
};

/// Setup only. Keys are stable machine-readable identifiers; the label
/// is presentation metadata. Empty units are allowed for unitless values.
inline void validate_parameter_descriptor(const ParameterDescriptor& d)
{
    if (d.id.value == 0 || d.key.empty() || d.label.empty() ||
        !std::isfinite(d.minimum) || !std::isfinite(d.maximum) ||
        d.minimum >= d.maximum || !d.accepts(d.default_value)) {
        throw std::invalid_argument("Invalid parameter descriptor");
    }
}

}  // namespace grafite

#endif  // GRAFITE_CONTROL_PARAMETER_HPP
