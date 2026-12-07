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

#ifndef GRAFITE_EXAMPLE_NATIVE_SYNTH_COMMON_HPP
#define GRAFITE_EXAMPLE_NATIVE_SYNTH_COMMON_HPP

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

#include "grafite/io/audio_processor.hpp"
#include "grafite/io/parameter_input.hpp"
#include "monophonic_voice.hpp"
#include "polyphonic_synth_voice.hpp"
#include "../apps/common/synthesis/application_support.hpp"

namespace grafite::examples::native_synth {

using io::AudioProcessor;
using app::synthesis::Meter;
using app::synthesis::ratio;
using app::synthesis::bind_example_cc;
using app::synthesis::report_live_state;
using app::synthesis::report_voices;

inline unsigned long integer(const char* value)
{
    std::size_t end = 0;
    const std::string text(value);
    const auto n = std::stoul(text, &end);
    if (end != text.size() || text.empty() || text[0] == '-') {
        throw std::invalid_argument("Invalid integer");
    }
    return n;
}

inline dsp::Waveform parse_waveform(const std::string& value)
{
    if (value == "sine") return dsp::Waveform::sine;
    if (value == "triangle") return dsp::Waveform::triangle;
    if (value == "saw") return dsp::Waveform::saw;
    if (value == "square") return dsp::Waveform::square;
    throw std::invalid_argument("Waveform must be sine, triangle, saw or square");
}

inline double real(const char* value)
{
    std::size_t end = 0;
    const std::string text(value);
    const auto n = std::stod(text, &end);
    if (end != text.size() || !std::isfinite(n)) {
        throw std::invalid_argument("Invalid numeric argument");
    }
    return n;
}

inline dsp::FilterMode parse_filter(const std::string& value)
{
    if (value == "lp") return dsp::FilterMode::lowpass;
    if (value == "hp") return dsp::FilterMode::highpass;
    if (value == "bp") return dsp::FilterMode::bandpass;
    if (value == "notch") return dsp::FilterMode::notch;
    throw std::invalid_argument("Filter must be lp, hp, bp or notch");
}

inline examples::Modulation parse_modulation(const std::string& value)
{
    using examples::Modulation;
    if (value == "off") return Modulation::off;
    if (value == "vibrato") return Modulation::vibrato;
    if (value == "tremolo") return Modulation::tremolo;
    if (value == "wah") return Modulation::wah;
    if (value == "all") return Modulation::all;
    if (value == "wheel") return Modulation::wheel;
    throw std::invalid_argument("Modulation: off, vibrato, tremolo, wah, all or wheel");
}

struct Options {
    std::string mod_name = "off";
    double bend_range = 2;
    unsigned long voices = 0;
    bool voices_seen = false;
    bool profile = false;
    std::string output = "default";
    unsigned long index = 0, seconds = 30, channel = 1;
    double gain = 0.1;
    std::string shape = "sine", filter_name = "off";
    dsp::Waveform waveform = dsp::Waveform::sine;
    std::optional<dsp::SvfSpec> filter;
    Modulation modulation = Modulation::off;
    double smoothing_seconds = 0.005;
    dsp::VoiceMix mix = dsp::VoiceMix::capacity;
    double steal_seconds = 0.003;
    dsp::VoiceOverlapSpec overlap;
    bool state = false, cc_map = false, control_demo = false;
};

inline Options parse_options(int argc, char** argv, std::size_t source_count,
                             bool allow_output = false)
{
    std::string mod_name = "off";
    double bend_range = 2;
    unsigned long voices = 0; // omitted: legacy monophonic controller
    bool mod_seen = false, bend_seen = false, voices_seen = false;
    bool profile = false, output_seen = false;
    bool smooth_seen = false, mix_seen = false, steal_seen = false;
    bool reserve_seen = false, overlap_seen = false, state = false;
    bool cc_map = false, control_demo = false;
    dsp::VoiceOverlapSpec overlap;
    double steal_seconds = 0.003;
    double smoothing_seconds = 0.005;
    dsp::VoiceMix mix = dsp::VoiceMix::capacity;
    std::string output = "default";
    while (argc > 1) {
        const std::string arg(argv[argc - 1]);
        if (arg.starts_with("--mod=") && !mod_seen) {
            mod_name = arg.substr(6);
            mod_seen = true;
        } else if (arg.starts_with("--bend=") && !bend_seen) {
            bend_range = real(arg.c_str() + 7);
            bend_seen = true;
        } else if (arg.starts_with("--voices=") && !voices_seen) {
            voices = integer(arg.c_str() + 9);
            if (!voices || voices > dsp::VoiceAllocator::max_voices) {
                throw std::invalid_argument("Voices must be in [1,128]");
            }
            voices_seen = true;
        } else if (arg.starts_with("--smooth-ms=") && !smooth_seen) {
            smoothing_seconds = real(arg.c_str() + 12) / 1000;
            if (smoothing_seconds < 0 || smoothing_seconds > 60)
                throw std::invalid_argument("Smoothing must be in [0,60000] ms");
            smooth_seen = true;
        } else if (arg.starts_with("--reserve=") && !reserve_seen) {
            overlap.reserve_voices = integer(arg.c_str() + 10);
            if (overlap.reserve_voices > dsp::PolyphonicVoiceNode::max_reserve_voices)
                throw std::invalid_argument("Reserve must be in [0,32]");
            reserve_seen = true;
        } else if (arg.starts_with("--overlap-ms=") && !overlap_seen) {
            overlap.release_seconds = real(arg.c_str() + 13) / 1000;
            if (overlap.release_seconds <= 0 || overlap.release_seconds > 0.1)
                throw std::invalid_argument("Overlap must be in (0,100] ms");
            overlap_seen = true;
        } else if (arg.starts_with("--steal-ms=") && !steal_seen) {
            steal_seconds = real(arg.c_str() + 11) / 1000;
            if (steal_seconds < 0 || steal_seconds > 0.1)
                throw std::invalid_argument("Steal transition must be in [0,100] ms");
            steal_seen = true;
        } else if (arg.starts_with("--mix=") && !mix_seen) {
            const auto name = arg.substr(6);
            if (name == "capacity") mix = dsp::VoiceMix::capacity;
            else if (name == "sqrt") mix = dsp::VoiceMix::root_capacity;
            else if (name == "unity") mix = dsp::VoiceMix::unity;
            else throw std::invalid_argument("Mix: capacity, sqrt or unity");
            mix_seen = true;
        } else if (allow_output && arg.starts_with("--output=") &&
                   !output_seen) {
            output = arg.substr(9);
            if (output.empty()) throw std::invalid_argument("Empty PCM name");
            output_seen = true;
        } else if (arg == "--cc-map" && !cc_map) {
            cc_map = true;
        } else if (arg == "--control-demo" && !control_demo) {
            control_demo = true;
        } else if (arg == "--state" && !state) {
            state = true;
        } else if (arg == "--profile" && !profile) {
            profile = true;
        } else {
            break;
        }
        --argc;
    }
    const auto modulation = parse_modulation(mod_name);
    if ((mix_seen || steal_seen || reserve_seen || overlap_seen || state ||
         cc_map || control_demo) && !voices_seen)
        throw std::invalid_argument("Mix/steal/state/control options require --voices");
    if (overlap_seen && !overlap.reserve_voices)
        throw std::invalid_argument("Overlap duration requires a positive reserve");
    if (overlap.reserve_voices && !steal_seconds)
        throw std::invalid_argument("Reserve requires a positive fallback steal duration");
    if (argc < 2 || argc > 9) {
        throw std::invalid_argument("Too many arguments");
    }
    const auto index = integer(argv[1]);
    const auto seconds = argc > 2 ? integer(argv[2]) : 30;
    const auto gain = argc > 3 ? ratio(argv[3]) : 0.1;
    const auto channel = argc > 4 ? integer(argv[4]) : 1;
    const std::string shape = argc > 5 ? argv[5] : "sine";
    const auto waveform = parse_waveform(shape);
    const std::string filter_name = argc > 6 ? argv[6] : "off";
    std::optional<dsp::SvfSpec> filter;
    if (filter_name != "off") {
        filter = dsp::SvfSpec{parse_filter(filter_name),
            argc > 7 ? real(argv[7]) : 1000.0,
            argc > 8 ? real(argv[8]) : 0.7071067811865476};
    } else if (argc > 7) {
        throw std::invalid_argument("Cutoff/Q require an active filter");
    }
    if (index >= source_count || !seconds || seconds > 3600 ||
        !channel || channel > 16) {
        throw std::invalid_argument("Invalid source, duration or MIDI channel");
    }
    return {mod_name, bend_range, voices, voices_seen, profile, output,
            index, seconds, channel, gain, shape, filter_name, waveform,
            filter, modulation, smoothing_seconds, mix, steal_seconds, overlap, state || cc_map || control_demo,
            cc_map, control_demo};
}

// Application-thread demo, separate SPSC queue from the MIDI producer.
// Alternate modest gain/cutoff targets once per second while playing.
class ControlDemo {
public:
    ControlDemo(std::span<const ParameterDescriptor> schema,
                const io::ProcessingClock& clock,
                event::ScheduledEventQueue& queue, FrameIndex lead,
                double gain, bool filter)
        : input_(schema, clock, queue, lead), queue_(queue),
          gain_(gain), filter_(filter) {}

    void tick()
    {
        const auto now = std::chrono::steady_clock::now();
        if (now < next_) return;
        next_ = now + std::chrono::seconds(1);
        const auto time = io::monotonic_now();
        send(time, dsp::PolyphonicVoiceNode::master_gain_id,
             low_ ? gain_ * 0.25 : gain_);
        if (filter_) send(time, filter_cutoff_id, low_ ? 300 : 3000);
        low_ = !low_;
    }

    // Only after the audio consumer stops.
    bool report() const
    {
        const auto q = queue_.stats();
        std::cout << "control_accepted=" << accepted_
                  << " control_rejected=" << rejected_
                  << " control_delivered=" << q.delivered
                  << " control_late=" << q.late
                  << " control_dropped=" << q.dropped
                  << " control_adjusted=" << adjusted_
                  << " control_max_adjustment=" << max_adjustment_ << '\n';
        return accepted_ > 0 && accepted_ == q.delivered &&
               !rejected_ && !q.late && !q.dropped;
    }

private:
    void send(io::HostTime time, ParameterId id, double target)
    {
        FrameIndex adjustment = 0;
        const auto result = input_.submit_arrival(time, id, target, adjustment);
        if (result == io::ParameterSubmitResult::accepted) {
            ++accepted_;
            if (adjustment) ++adjusted_;
            max_adjustment_ = std::max(max_adjustment_, adjustment);
        } else {
            ++rejected_;
            std::cerr << "Control submit rejected: " << static_cast<int>(result) << '\n';
        }
    }

    io::ParameterInput input_;
    event::ScheduledEventQueue& queue_;
    double gain_;
    bool filter_, low_ = true;
    std::chrono::steady_clock::time_point next_{};
    std::uint64_t accepted_ = 0, rejected_ = 0, adjusted_ = 0;
    FrameIndex max_adjustment_ = 0;
};

}  // namespace grafite::examples::native_synth

#endif
