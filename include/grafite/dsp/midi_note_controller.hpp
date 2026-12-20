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

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <limits>
#include <optional>

#include "grafite/control/parameter_smoother.hpp"
#include "grafite/core/node.hpp"
#include "grafite/event/midi_event.hpp"

namespace grafite::dsp {

/// Optional extended contract, with a separate parameter event input.
struct MidiArticulationSpec {
    double glide_seconds = 0;
    double priority = 0;    // last, low, high
    double glide_mode = 0;  // legato, always
    std::optional<double> retrigger = {}; // opt in: legato, note_on, selection
};

/// Monophonic MIDI 1.0 controller for one channel (0..15).
/// Mono sampled outputs, in index order: bent frequency (Hz), gate,
/// velocity, modulation wheel [0,1], bend [-1,1], sustain (0/1),
/// all-sound-off pulse (0/1), optional musical retrigger pulse (0/1).
/// Original seven outputs remain compatible. Default last-note priority
/// and legato behavior are unchanged. Duplicate
/// note-on refreshes priority. Note-on velocity zero is note-off.
/// Sustain retains released notes until pedal-up. CC123 releases keys
/// respecting sustain; CC120 clears all notes and emits a kill pulse.
/// CC121 centers bend, clears wheel and releases sustain-held notes.
/// Retain pitch/velocity after normal final release for the ADSR tail.
/// Bend range is fixed at construction, in semitones. Optional velocity
/// smoothing affects legato transitions only; new attacks and kill snap.
class MidiNoteController final : public Node {
public:
    static constexpr ParameterId glide_id{1}, priority_id{2}, glide_mode_id{3},
                                 retrigger_id{4};

    explicit MidiNoteController(unsigned channel = 0, double bend_range = 2,
                                double velocity_smoothing_seconds = 0,
                                std::optional<MidiArticulationSpec> articulation = {})
        : channel_(channel), bend_range_(bend_range),
          velocity_smoother_(velocity_smoothing_seconds),
          parameters_(descriptors(articulation)), articulated_(articulation.has_value()),
          retrigger_(articulation && articulation->retrigger.has_value())
    {
        if (channel > 15 || !std::isfinite(bend_range) ||
            bend_range < 0 || bend_range > 24) {
            throw std::invalid_argument("Invalid MIDI controller configuration");
        }
        (void)add_event_input();
        if (articulated_) (void)add_event_input();
        for (unsigned i = 0; i < (retrigger_ ? 8U : 7U); ++i) {
            (void)add_audio_output(1);
        }
        for (std::size_t n = 0; n < frequency_.size(); ++n) {
            frequency_[n] = static_cast<Sample>(
                440.0 * std::exp2((static_cast<double>(n) - 69.0) / 12.0));
        }
    }

    [[nodiscard]] event::InputCapabilities event_input_capabilities(
        EventInputIndex index
    ) const noexcept override
    {
        return {index.value == 0, articulated_ && index.value == 1};
    }

    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index) const noexcept override
    {
        return index.value == 1 ? parameters_.descriptors() :
            std::span<const ParameterDescriptor>{};
    }

    std::optional<double> parameter_target(
        EventInputIndex index, ParameterId id) const noexcept override
    {
        return index.value == 1 ? parameters_.target(id) : std::nullopt;
    }

    void prepare(const ProcessSpec& spec) override
    {
        if (articulated_ && (!std::isfinite(spec.sample_rate) ||
            spec.sample_rate <= 0 ||
            std::ceil(5 * spec.sample_rate) >=
                static_cast<double>(std::numeric_limits<FrameCount>::max())))
            throw std::invalid_argument("Invalid glide sample rate");
        rate_ = spec.sample_rate;
        velocity_smoother_.prepare(spec.sample_rate);
        reset();
    }

    void reset() noexcept override
    {
        parameters_.reset();
        held_ = 0;
        selected_ = 128;
        pressed_.fill(false);
        pitch_ = frequency_[69];
        velocity_ = wheel_ = bend_ = 0;
        velocity_smoother_.reset(0);
        bend_ratio_ = 1;
        sustain_ = kill_ = false;
        glide_current_ = glide_target_ = pitch_;
        glide_step_ = 0;
        glide_remaining_ = 0;
        has_played_ = false;
    }

    void process(const ProcessContext& context) noexcept override
    {
        const auto events = context.event_input(EventInputIndex{0});
        const auto controls = articulated_ ? context.event_input(EventInputIndex{1}) :
            event::ConstEventBufferView{};
        auto pitch = context.audio_output(AudioOutputIndex{0});
        auto gate = context.audio_output(AudioOutputIndex{1});
        auto velocity = context.audio_output(AudioOutputIndex{2});
        auto wheel = context.audio_output(AudioOutputIndex{3});
        auto bend = context.audio_output(AudioOutputIndex{4});
        auto sustain = context.audio_output(AudioOutputIndex{5});
        auto kill = context.audio_output(AudioOutputIndex{6});
        std::size_t cursor = 0, control_cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            const bool was_held = held_ != 0;
            const auto previous = selected_;
            std::bitset<128> attacks;
            kill_ = false;
            bool initialize = false, changed = false;
            while (control_cursor < controls.size() &&
                   controls[control_cursor].frame_offset() <= i) {
                const auto& e = controls[control_cursor++];
                if (e.frame_offset() != i ||
                    parameters_.apply(e) != ParameterUpdate::applied) continue;
                changed = true;
                const auto update = event::ParameterEvent::decode(e);
                initialize |= update && update->initialize;
            }
            // Parameters precede MIDI at equal offsets. Re-select only
            // once for the final control state at this sample.
            if (changed) select_active();
            while (cursor < events.size() &&
                   events[cursor].frame_offset() <= i) {
                if (events[cursor].frame_offset() == i) {
                    apply(events[cursor], attacks);
                }
                ++cursor;
            }
            const double hz = articulated_ ? glide(was_held, initialize) : pitch_;
            pitch(0, i) = static_cast<Sample>(hz * bend_ratio_);
            gate(0, i) = held_ ? 1.0F : 0.0F;
            if (kill_ || (!was_held && held_)) {
                velocity_smoother_.reset(velocity_);
            } else {
                velocity_smoother_.set_target(velocity_);
            }
            velocity(0, i) = static_cast<Sample>(velocity_smoother_.next());
            wheel(0, i) = wheel_;
            bend(0, i) = bend_;
            sustain(0, i) = sustain_ ? 1.0F : 0.0F;
            kill(0, i) = kill_ ? 1.0F : 0.0F;
            if (retrigger_) {
                const auto policy = parameters_.value(3);
                // A nonempty eligible set always has a selected note < 128.
                const bool pulse = policy != 0 && was_held && held_ && !kill_ &&
                    (attacks[selected_] || (policy == 2 && previous != selected_));
                context.audio_output(AudioOutputIndex{7})(0, i) = pulse ? 1.0F : 0.0F;
            }
        }
    }

private:
    static std::vector<ParameterDescriptor> descriptors(
        const std::optional<MidiArticulationSpec>& spec)
    {
        if (!spec) return {};
        std::vector<ParameterDescriptor> result{
            {glide_id, "glide", "Glide time", "s", 0, 5, spec->glide_seconds},
            {priority_id, "priority", "Note priority", "", 0, 2, spec->priority,
             {{0, "last"}, {1, "low"}, {2, "high"}}},
            {glide_mode_id, "glide_mode", "Glide mode", "", 0, 1, spec->glide_mode,
             {{0, "legato"}, {1, "always"}}}
        };
        if (spec->retrigger)
            result.push_back({retrigger_id, "retrigger", "Envelope retrigger", "",
                0, 2, *spec->retrigger,
                {{0, "legato"}, {1, "note_on"}, {2, "selection"}}});
        return result;
    }

    void select_active() noexcept
    {
        if (!held_) {
            selected_ = 128;
            return;
        }
        auto active = order_[held_ - 1];
        if (articulated_) {
            const auto priority = parameters_.value(1);
            if (priority != 0) {
                for (std::size_t i = 0; i < held_; ++i)
                    active = priority == 1 ? std::min(active, order_[i]) :
                                              std::max(active, order_[i]);
            }
        }
        selected_ = active;
        pitch_ = frequency_[active];
        velocity_ = static_cast<Sample>(velocities_[active]) / 127.0F;
    }

    void snap_glide() noexcept
    {
        glide_current_ = glide_target_ = pitch_;
        glide_step_ = 0;
        glide_remaining_ = 0;
    }

    double glide(bool was_held, bool initialize) noexcept
    {
        const bool always = parameters_.value(2) == 1;
        if (kill_ || initialize || (!was_held && held_ &&
                                    (!has_played_ || !always))) {
            snap_glide();
        } else if (pitch_ != glide_target_) {
            const auto count = static_cast<FrameCount>(
                std::ceil(parameters_.value(0) * rate_));
            if (!held_ || !has_played_ || !count) snap_glide();
            else {
                glide_target_ = pitch_;
                glide_remaining_ = count;
                glide_step_ = (glide_target_ - glide_current_) / count;
            }
        }
        if (kill_) has_played_ = false;
        if (held_) has_played_ = true;
        if (glide_remaining_ && --glide_remaining_ == 0)
            glide_current_ = glide_target_;
        else if (glide_remaining_) glide_current_ += glide_step_;
        return glide_current_;
    }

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

    void release_unpressed() noexcept
    {
        std::size_t kept = 0;
        for (std::size_t i = 0; i < held_; ++i) {
            if (pressed_[order_[i]]) {
                order_[kept++] = order_[i];
            }
        }
        held_ = kept;
    }

    void set_bend(unsigned value) noexcept
    {
        const int centered = static_cast<int>(value) - 8192;
        bend_ = static_cast<Sample>(
            centered / (centered < 0 ? 8192.0 : 8191.0));
        bend_ratio_ = std::exp2(bend_range_ * bend_ / 12.0);
    }

    void control(std::uint8_t cc, std::uint8_t value) noexcept
    {
        switch (cc) {
        case 1:
            wheel_ = static_cast<Sample>(value) / 127.0F;
            break;
        case 64:
            sustain_ = value >= 64;
            if (!sustain_) release_unpressed();
            break;
        case 120:
            held_ = 0;
            pressed_.fill(false);
            velocity_ = 0;
            kill_ = true;
            break;
        case 121:
            wheel_ = 0;
            set_bend(8192);
            sustain_ = false;
            release_unpressed();
            break;
        case 123:
            pressed_.fill(false);
            if (!sustain_) held_ = 0;
            break;
        default: break;
        }
    }

    void apply(const event::Event& e, std::bitset<128>& attacks) noexcept
    {
        using event::MidiEvent;
        if (MidiEvent::size(e) != 3) return;
        const auto status = MidiEvent::byte(e, 0);
        const auto note = MidiEvent::byte(e, 1);
        const auto value = MidiEvent::byte(e, 2);
        if ((status & 0x0f) != channel_ || note >= 128 || value >= 128) {
            return;
        }
        const auto kind = status & 0xf0;
        if (kind == 0xb0) {
            control(note, value);
        } else if (kind == 0xe0) {
            set_bend(static_cast<unsigned>(note) |
                     (static_cast<unsigned>(value) << 7));
        } else if (kind == 0x90 && value != 0) {
            remove(note);
            order_[held_++] = note; // At most 128 distinct notes.
            pressed_[note] = true;
            velocities_[note] = value;
            if (retrigger_) attacks.set(note);
        } else if (kind == 0x80 || kind == 0x90) {
            pressed_[note] = false;
            if (!sustain_) remove(note);
        } else {
            return;
        }
        select_active();
    }

    const unsigned channel_;
    const double bend_range_;
    ParameterSmoother velocity_smoother_;
    ParameterBank parameters_;
    const bool articulated_, retrigger_;
    double rate_ = 48000, glide_current_ = 440, glide_target_ = 440, glide_step_ = 0;
    FrameCount glide_remaining_ = 0;
    bool has_played_ = false;
    std::array<Sample, 128> frequency_{};
    std::array<std::uint8_t, 128> order_{};
    std::array<std::uint8_t, 128> velocities_{};
    std::array<bool, 128> pressed_{};
    std::size_t held_ = 0, selected_ = 128;
    Sample pitch_ = 440, velocity_ = 0, wheel_ = 0, bend_ = 0;
    double bend_ratio_ = 1;
    bool sustain_ = false, kill_ = false;
};

}  // namespace grafite::dsp

#endif  // GRAFITE_DSP_MIDI_NOTE_CONTROLLER_HPP
