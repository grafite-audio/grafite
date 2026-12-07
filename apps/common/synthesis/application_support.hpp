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

#ifndef GRAFITE_APP_SYNTHESIS_APPLICATION_SUPPORT_HPP
#define GRAFITE_APP_SYNTHESIS_APPLICATION_SUPPORT_HPP

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

#include "grafite/io/audio_processor.hpp"
#include "polyphonic_synth_voice.hpp"

namespace grafite::app::synthesis {

using io::AudioProcessor;

/// Shared application metering on the audio thread; inspect after output stop.
class Meter final : public AudioProcessor {
public:
    explicit Meter(AudioProcessor& inner) : inner_(inner) {}

    void begin_render_batch(std::optional<io::HostTime> time) noexcept override
    {
        inner_.begin_render_batch(time);
    }

    void end_render_batch() noexcept override
    {
        inner_.end_render_batch();
    }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        inner_.process(inputs, outputs, frames);
        for (auto out : outputs) {
            for (ChannelCount ch = 0; ch < out.channels(); ++ch) {
                for (FrameCount i = 0; i < frames; ++i) {
                    const double x = out(ch, i);
                    if (std::isfinite(x)) {
                        ++finite;
                        sum += x * x;
                        peak = std::max(peak, std::abs(x));
                    } else {
                        ++nonfinite;
                    }
                }
            }
        }
    }

    AudioProcessor& inner_;
    std::uint64_t finite = 0, nonfinite = 0;
    double sum = 0, peak = 0;
};

inline double ratio(const char* value)
{
    std::size_t end = 0;
    const std::string text(value);
    const auto n = std::stod(text, &end);
    if (end != text.size() || !std::isfinite(n) || n < 0 || n > 1) {
        throw std::invalid_argument("Gain must be in [0,1]");
    }
    return n;
}

// Application opt-in bindings. Absent modules are skipped. Gain is
// deliberately capped at the initial command-line gain for safe headroom.
inline void bind_example_cc(dsp::PolyphonicVoiceNode& poly, double gain)
{
    const auto schema = poly.parameter_descriptors(
        dsp::PolyphonicVoiceNode::parameter_input);
    const auto bind = [&](unsigned cc, ParameterId id, double lo, double hi,
                          ControlScale scale = ControlScale::linear) {
        if (lo >= hi) return;
        const auto d = std::find_if(schema.begin(), schema.end(),
            [id](const auto& item) { return item.id == id; });
        if (d == schema.end()) return;
        poly.bind_midi_cc({cc, id, lo, hi, scale});
        std::cout << "cc=" << cc << " parameter=" << d->key
                  << " min=" << lo << " max=" << hi << '\n';
    };
    bind(7, dsp::PolyphonicVoiceNode::master_gain_id, 0, gain);
    bind(74, filter_cutoff_id, 20, 10000, ControlScale::logarithmic);
    bind(71, filter_q_id, 0.1, 10, ControlScale::logarithmic);
    bind(73, attack_id, 0, 1);
    bind(75, decay_id, 0, 1);
    bind(70, sustain_id, 0, 1);
    bind(72, release_id, 0, 1);
    bind(76, vibrato_rate_id, 0, 20);
    bind(77, vibrato_depth_id, 0, 0.1);
}

// Consumer-thread display: never inspect live allocator or node values.
inline void report_live_state(dsp::PolyphonicVoiceNode& poly)
{
    const auto* state = poly.read_state();
    if (!state) return;
    std::size_t active = 0, releasing = 0;
    for (const auto& voice : state->voices) {
        if (voice.phase == dsp::VoicePhase::active) ++active;
        if (voice.phase == dsp::VoicePhase::releasing) ++releasing;
    }
    std::cout << "state_seq=" << state->sequence
              << " frame_end=" << state->frame_end
              << " active=" << active << " releasing=" << releasing
              << " tails=" << state->active_tails
              << " pending=" << state->pending_transitions
              << " master_target=" << state->parameters[0].target
              << " master_effective=" << state->master_gain_effective
              << " sustain=" << state->sustain << " notes=";
    for (const auto& voice : state->voices)
        if (voice.phase != dsp::VoicePhase::idle)
            std::cout << static_cast<unsigned>(voice.note) << ',';
    std::cout << " mapped_cc=" << state->mapped_cc << " params=";
    for (const auto& p : state->parameters)
        std::cout << p.id.value << ':' << p.target << ',';
    std::cout << '\n' << std::flush;
}

inline bool report_voices(const dsp::PolyphonicVoiceNode* poly)
{
    if (!poly) return true;
    // Read allocator state only after audio has stopped.
    std::size_t idle = 0, active = 0, releasing = 0, pressed = 0;
    const auto& allocator = poly->allocator();
    for (std::size_t i = 0; i < allocator.size(); ++i) {
        if (allocator.voice(i).pressed) ++pressed;
        switch (allocator.voice(i).phase) {
        case dsp::VoicePhase::idle: ++idle; break;
        case dsp::VoicePhase::active: ++active; break;
        case dsp::VoicePhase::releasing: ++releasing; break;
        }
    }
    std::cout << "voice_capacity=" << allocator.size()
              << " idle=" << idle << " active=" << active
              << " releasing=" << releasing
              << " pressed=" << pressed
              << " sustain=" << allocator.sustain()
              << " pending_stolen=" << allocator.pending_stolen_notes()
              << '\n';
    const auto v = allocator.stats();
    std::cout << "peak_active=" << v.peak_active
              << " peak_occupied=" << v.peak_occupied
              << " steals=" << v.steals
              << " steal_transitions=" << poly->steal_transitions()
              << " reserve_capacity=" << poly->reserve_capacity()
              << " overlap_transitions=" << poly->overlap_transitions()
              << " overlap_fallbacks=" << poly->overlap_fallbacks()
              << " peak_tails=" << poly->peak_tails()
              << " active_tails=" << poly->active_tails()
              << " pending_transitions=" << poly->pending_transitions()
              << " note_ons=" << v.note_ons
              << " rejected_note_ons=" << v.rejected_note_ons
              << " note_offs=" << v.note_offs
              << " stale_note_offs=" << v.stale_note_offs
              << " unmatched_note_offs=" << v.unmatched_note_offs << '\n';
    for (std::size_t i = 0; i < allocator.size(); ++i) {
        const auto& voice = allocator.voice(i);
        if (voice.phase != dsp::VoicePhase::idle) {
            std::cout << "remaining_voice=" << i
                      << " note=" << static_cast<unsigned>(voice.note)
                      << " pressed=" << voice.pressed
                      << " releasing="
                      << (voice.phase == dsp::VoicePhase::releasing)
                      << '\n';
        }
    }
    return idle == allocator.size() && pressed == 0 &&
           !allocator.sustain() && allocator.pending_stolen_notes() == 0 &&
           v.rejected_note_ons == 0 && poly->pending_transitions() == 0;
}

}  // namespace grafite::app::synthesis

#endif
