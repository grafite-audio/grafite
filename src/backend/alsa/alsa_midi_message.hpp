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

#ifndef GRAFITE_ALSA_MIDI_MESSAGE_HPP
#define GRAFITE_ALSA_MIDI_MESSAGE_HPP

#include <alsa/asoundlib.h>
#include <array>
#include <cstdint>
#include <span>

namespace grafite::backend::alsa::detail {

enum class DecodeResult { message, invalid, unsupported };

struct ShortMessage {
    std::array<std::uint8_t, 3> bytes{};
    unsigned size = 0;
    [[nodiscard]] std::span<const std::uint8_t> view() const noexcept
    { return {bytes.data(), size}; }
};

/// Translate one native event; never synthesize running status or expand
/// compound controller events. Reject invalid fields before narrowing.
inline DecodeResult decode(const snd_seq_event_t& e,
                           ShortMessage& out) noexcept
{
    out = {};
    auto set = [&](int status, int a, int b, unsigned size) {
        if (a < 0 || a > 127 || b < 0 || b > 127) {
            return DecodeResult::invalid;
        }
        out.bytes = {static_cast<std::uint8_t>(status),
                     static_cast<std::uint8_t>(a),
                     static_cast<std::uint8_t>(b)};
        out.size = size;
        return DecodeResult::message;
    };
    auto channel = [&](int status, unsigned ch, int a, int b,
                       unsigned size) {
        return ch < 16 ? set(status | ch, a, b, size)
                       : DecodeResult::invalid;
    };
    const auto& n = e.data.note;
    const auto& c = e.data.control;
    switch (e.type) {
    case SND_SEQ_EVENT_NOTEON:
        return channel(0x90, n.channel, n.note, n.velocity, 3);
    case SND_SEQ_EVENT_NOTEOFF:
        return channel(0x80, n.channel, n.note, n.velocity, 3);
    case SND_SEQ_EVENT_KEYPRESS:
        return channel(0xa0, n.channel, n.note, n.velocity, 3);
    case SND_SEQ_EVENT_CONTROLLER:
        if (c.param > 127) return DecodeResult::invalid;
        return channel(0xb0, c.channel, c.param, c.value, 3);
    case SND_SEQ_EVENT_PGMCHANGE:
        return channel(0xc0, c.channel, c.value, 0, 2);
    case SND_SEQ_EVENT_CHANPRESS:
        return channel(0xd0, c.channel, c.value, 0, 2);
    case SND_SEQ_EVENT_PITCHBEND:
        if (c.value < -8192 || c.value > 8191)
            return DecodeResult::invalid;
        return channel(0xe0, c.channel, (c.value + 8192) & 127,
                       (c.value + 8192) >> 7, 3);
    case SND_SEQ_EVENT_QFRAME: return set(0xf1, c.value, 0, 2);
    case SND_SEQ_EVENT_SONGPOS:
        if (c.value < 0 || c.value > 16383) return DecodeResult::invalid;
        return set(0xf2, c.value & 127, c.value >> 7, 3);
    case SND_SEQ_EVENT_SONGSEL: return set(0xf3, c.value, 0, 2);
    case SND_SEQ_EVENT_TUNE_REQUEST: return set(0xf6, 0, 0, 1);
    case SND_SEQ_EVENT_CLOCK: return set(0xf8, 0, 0, 1);
    case SND_SEQ_EVENT_START: return set(0xfa, 0, 0, 1);
    case SND_SEQ_EVENT_CONTINUE: return set(0xfb, 0, 0, 1);
    case SND_SEQ_EVENT_STOP: return set(0xfc, 0, 0, 1);
    case SND_SEQ_EVENT_SENSING: return set(0xfe, 0, 0, 1);
    case SND_SEQ_EVENT_RESET: return set(0xff, 0, 0, 1);
    default: return DecodeResult::unsupported;
    }
}

}  // namespace grafite::backend::alsa::detail

#endif
