// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <stdexcept>

#include "grafite/core/types.hpp"

namespace grafite::test {

// Offline test helpers. Statistics describe finite samples only;
// callers must also verify nonfinite == 0 for a valid DSP result.
// Empty/all-invalid input has zero statistics and zero finite samples.
struct SignalMetrics {
    std::size_t finite = 0;
    std::size_t nonfinite = 0;
    double peak = 0;
    double rms = 0;
    double dc = 0;
};

inline SignalMetrics signal_metrics(std::span<const Sample> signal)
{
    SignalMetrics m;
    double sum = 0, squares = 0;
    for (double value : signal) {
        if (!std::isfinite(value)) {
            ++m.nonfinite;
            continue;
        }
        ++m.finite;
        m.peak = std::max(m.peak, std::abs(value));
        sum += value;
        squares += value * value;
    }
    if (m.finite) {
        const auto n = static_cast<double>(m.finite);
        m.dc = sum / n;
        m.rms = std::sqrt(squares / n);
    }
    return m;
}

struct ErrorMetrics {
    std::size_t finite_pairs = 0;
    std::size_t nonfinite_pairs = 0;
    double max_absolute = 0;
    double rms = 0;
};

inline ErrorMetrics error_metrics(std::span<const Sample> actual,
                                  std::span<const Sample> expected)
{
    if (actual.size() != expected.size()) {
        throw std::invalid_argument("DSP comparison length mismatch");
    }
    ErrorMetrics m;
    double squares = 0;
    for (std::size_t i = 0; i < actual.size(); ++i) {
        const double a = actual[i], b = expected[i];
        if (!std::isfinite(a) || !std::isfinite(b)) {
            ++m.nonfinite_pairs;
            continue;
        }
        ++m.finite_pairs;
        const double error = a - b;
        m.max_absolute = std::max(m.max_absolute, std::abs(error));
        squares += error * error;
    }
    if (m.finite_pairs) {
        m.rms = std::sqrt(squares / static_cast<double>(m.finite_pairs));
    }
    return m;
}

} // namespace grafite::test
