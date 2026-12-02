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

#ifndef GRAFITE_DSP_CONTROL_MATH_HPP
#define GRAFITE_DSP_CONTROL_MATH_HPP

#include <cmath>
#include <limits>
#include <stdexcept>

#include "grafite/core/node.hpp"

namespace grafite::dsp {

enum class ControlOperation { add, multiply };

/// Two mono sampled inputs, one mono output: bias + scale * (a op b).
/// An unconnected input is zero, so add supports affine transforms.
/// No implicit unit conversion or clamp; invalid/nonrepresentable
/// results yield zero. Configuration immutable, no state or allocation.
class ControlMathNode final : public Node {
public:
    explicit ControlMathNode(ControlOperation op = ControlOperation::add,
                             double scale = 1, double bias = 0)
        : op_(op), scale_(scale), bias_(bias)
    {
        if ((op != ControlOperation::add && op != ControlOperation::multiply)
            || !std::isfinite(scale) || !std::isfinite(bias)) {
            throw std::invalid_argument("Invalid control math configuration");
        }
        (void)add_audio_input(1);
        (void)add_audio_input(1);
        (void)add_audio_output(1);
    }

    [[nodiscard]]
    bool supports_realtime_reset() const noexcept override { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto a = context.audio_input(AudioInputIndex{0});
        const auto b = context.audio_input(AudioInputIndex{1});
        auto output = context.audio_output(AudioOutputIndex{0});
        for (FrameCount i = 0; i < context.frames(); ++i) {
            const double x = a(0, i), y = b(0, i);
            const double z = bias_ + scale_ *
                (op_ == ControlOperation::add ? x + y : x * y);
            output(0, i) = std::isfinite(z) &&
                std::abs(z) <= std::numeric_limits<Sample>::max() ?
                static_cast<Sample>(z) : 0;
        }
    }

private:
    const ControlOperation op_;
    const double scale_, bias_;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_CONTROL_MATH_HPP
