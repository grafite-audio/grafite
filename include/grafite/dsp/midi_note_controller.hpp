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

#ifndef GRAFITE_DSP_MIDI_NOTE_CONTROLLER_HPP
#define GRAFITE_DSP_MIDI_NOTE_CONTROLLER_HPP

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

#include "grafite/core/node.hpp"
#include "grafite/event/midi_event.hpp"

namespace grafite::dsp {

/// Monophonic MIDI 1.0 note controller for one channel (0..15).
/// Three mono sampled-control outputs: Hz, gate (0/1), velocity (0..1).
/// Last held note wins; overlapping notes are legato. Duplicate note-on
/// refreshes priority rather than adding another held instance.
/// Note-on velocity zero is note-off. CC123 clears all held notes.
/// Pitch and velocity are retained after final release for the tail.
/// No sustain pedal, pitch bend, channel merging or voice allocation.
class MidiNoteController final : public Node {
public:
    explicit MidiNoteController(unsigned channel = 0) : channel_(channel)
    {
        if (channel > 15) {
            throw std::invalid_argument("Invalid MIDI channel");
        }
        (void)add_event_input();
        for (unsigned i = 0; i < 3; ++i) {
            (void)add_audio_output(1);
        }
        for (std::size_t n = 0; n < frequency_.size(); ++n) {
            frequency_[n] = static_cast<Sample>(
                440.0 * std::exp2((static_cast<double>(n) - 69.0) / 12.0));
        }
    }

    void prepare(const ProcessSpec&) override { reset(); }

    void reset() noexcept override
    {
        held_ = 0;
        pitch_ = frequency_[69];
        velocity_ = 0;
    }

    void process(const ProcessContext& context) noexcept override
    {
        const auto events = context.event_input(EventInputIndex{0});
        auto pitch = context.audio_output(AudioOutputIndex{0});
        auto gate = context.audio_output(AudioOutputIndex{1});
        auto velocity = context.audio_output(AudioOutputIndex{2});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() &&
                   events[cursor].frame_offset() <= i) {
                if (events[cursor].frame_offset() == i) {
                    apply(events[cursor]);
                }
                ++cursor;
            }
            pitch(0, i) = pitch_;
            gate(0, i) = held_ ? 1.0F : 0.0F;
            velocity(0, i) = velocity_;
        }
    }

private:
    void remove(std::uint8_t note) noexcept
    {
        for (std::size_t i = 0; i < held_; ++i) {
            if (order_[i] == note) {
                for (std::size_t j = i + 1; j < held_; ++j) {
                    order_[j - 1] = order_[j];
                }
                --held_;
                return;
            }
        }
    }

    void apply(const event::Event& e) noexcept
    {
        using event::MidiEvent;
        if (MidiEvent::size(e) != 3) {
            return;
        }
        const auto status = MidiEvent::byte(e, 0);
        const auto note = MidiEvent::byte(e, 1);
        const auto value = MidiEvent::byte(e, 2);
        if ((status & 0x0f) != channel_ || note >= 128 || value >= 128) {
            return;
        }
        const auto kind = status & 0xf0;
        if (kind == 0xb0 && note == 123) {
            held_ = 0;
        } else if (kind == 0x90 && value != 0) {
            remove(note);
            order_[held_++] = note; // At most 128 distinct notes.
            velocities_[note] = value;
        } else if (kind == 0x80 || kind == 0x90) {
            remove(note);
        } else {
            return;
        }
        if (held_) {
            const auto active = order_[held_ - 1];
            pitch_ = frequency_[active];
            velocity_ = static_cast<Sample>(velocities_[active]) / 127.0F;
        }
    }

    const unsigned channel_;
    std::array<Sample, 128> frequency_{};
    std::array<std::uint8_t, 128> order_{};
    std::array<std::uint8_t, 128> velocities_{};
    std::size_t held_ = 0;
    Sample pitch_ = 440;
    Sample velocity_ = 0;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_MIDI_NOTE_CONTROLLER_HPP
