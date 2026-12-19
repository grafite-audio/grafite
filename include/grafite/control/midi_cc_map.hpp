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

#ifndef GRAFITE_CONTROL_MIDI_CC_MAP_HPP
#define GRAFITE_CONTROL_MIDI_CC_MAP_HPP

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <stdexcept>

#include "grafite/control/parameter.hpp"
#include "grafite/event/parameter_event.hpp"

namespace grafite {

enum class ControlScale { linear, logarithmic };

/// A mapping range in the parameter's native units; logarithmic requires
/// positive endpoints. CC is seven-bit absolute MIDI, not a relative encoder.
struct MidiCcBinding {
    unsigned cc = 0;
    ParameterId id;
    double minimum = 0, maximum = 1;
    ControlScale scale = ControlScale::linear;
};

/// Setup-only configuration. O(1) translation, no mutable DSP state.
/// Instrument-owned controllers (wheel, pedal, channel mode) and MIDI
/// bank selection, RPN/NRPN and Data Entry are not assignable.
class MidiCcMap {
public:
    static bool reserved(unsigned cc) noexcept
    {
        return cc == 0 || cc == 1 || cc == 6 || cc == 32 || cc == 38 ||
               cc == 64 || (cc >= 96 && cc <= 101) || cc >= 120;
    }

    void bind(MidiCcBinding binding, std::span<const ParameterDescriptor> schema)
    {
        const auto d = std::find_if(schema.begin(), schema.end(),
            [&](const auto& item) { return item.id == binding.id; });
        if (binding.cc >= 128 || reserved(binding.cc) ||
            d == schema.end() || d->discrete() || !d->accepts(binding.minimum) ||
            !d->accepts(binding.maximum) || binding.minimum >= binding.maximum ||
            (binding.scale != ControlScale::linear &&
             binding.scale != ControlScale::logarithmic) ||
            (binding.scale == ControlScale::logarithmic && binding.minimum <= 0)) {
            throw std::invalid_argument("Invalid MIDI CC binding");
        }
        if (entries_[binding.cc])
            throw std::invalid_argument("Duplicate MIDI CC binding");
        entries_[binding.cc] = binding;
    }

    [[nodiscard]] std::optional<event::Event> translate(
        FrameCount offset, unsigned cc, unsigned value) const noexcept
    {
        if (cc >= 128 || value > 127 || !entries_[cc]) return {};
        const auto& b = *entries_[cc];
        double target;
        if (!value) target = b.minimum;
        else if (value == 127) target = b.maximum;
        else {
            const double t = static_cast<double>(value) / 127;
            target = b.scale == ControlScale::logarithmic
                ? std::exp(std::lerp(std::log(b.minimum), std::log(b.maximum), t))
                : std::lerp(b.minimum, b.maximum, t);
            target = std::clamp(target, b.minimum, b.maximum);
        }
        return event::ParameterEvent::make(offset, b.id, target);
    }

private:
    std::array<std::optional<MidiCcBinding>, 128> entries_{};
};

}  // namespace grafite

#endif  // GRAFITE_CONTROL_MIDI_CC_MAP_HPP
