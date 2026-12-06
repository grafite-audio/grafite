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

#ifndef GRAFITE_CONTROL_PARAMETER_SMOOTHER_HPP
#define GRAFITE_CONTROL_PARAMETER_SMOOTHER_HPP

#include <cmath>
#include <limits>
#include <stdexcept>

#include "grafite/control/parameter_bank.hpp"
#include "grafite/core/types.hpp"

namespace grafite {

/// Linear sample-domain ramp. Zero seconds disables smoothing.
/// First sample at an update advances one step; the Nth reaches target.
/// Repeated targets do not restart ramps. Prepare outside the audio thread.
class ParameterSmoother {
public:
    explicit ParameterSmoother(double seconds = 0) : seconds_(seconds)
    {
        if (!std::isfinite(seconds) || seconds < 0 || seconds > 60) {
            throw std::invalid_argument("Invalid smoothing duration");
        }
    }

    void prepare(double sample_rate)
    {
        const double count = std::ceil(seconds_ * sample_rate);
        if (!std::isfinite(sample_rate) || sample_rate <= 0 ||
            !std::isfinite(count) ||
            count >= static_cast<double>(std::numeric_limits<FrameCount>::max())) {
            throw std::invalid_argument("Invalid smoothing sample rate");
        }
        length_ = static_cast<FrameCount>(count);
        reset(target_);
    }

    void reset(double value) noexcept
    {
        current_ = target_ = value;
        step_ = 0;
        remaining_ = 0;
    }

    void set_target(double value) noexcept
    {
        if (value == target_ || !std::isfinite(value)) return;
        if (!length_) {
            reset(value);
            return;
        }
        target_ = value;
        remaining_ = length_;
        step_ = (target_ - current_) / static_cast<double>(length_);
    }

    [[nodiscard]] double next() noexcept
    {
        if (remaining_ && --remaining_ == 0) current_ = target_;
        else if (remaining_) current_ += step_;
        return current_;
    }

    [[nodiscard]] double target() const noexcept { return target_; }
    [[nodiscard]] double current() const noexcept { return current_; }

private:
    const double seconds_;
    FrameCount length_ = 0, remaining_ = 0;
    double current_ = 0, target_ = 0, step_ = 0;
};

/// Observe a validated initialization event before ordinary target tracking.
inline void initialize_smoother(const event::Event& event,
    ParameterId id, double value, ParameterSmoother& smoother) noexcept
{
    const auto change = event::ParameterEvent::decode(event);
    if (change && change->initialize && change->id == id) {
        smoother.reset(value);
    }
}

}  // namespace grafite

#endif  // GRAFITE_CONTROL_PARAMETER_SMOOTHER_HPP
