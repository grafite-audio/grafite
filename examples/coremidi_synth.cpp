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

#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "grafite/backend/coreaudio/coreaudio_output_backend.hpp"
#include "grafite/backend/coremidi/coremidi_input.hpp"
#include "grafite/io/engine_audio_processor.hpp"
#include "grafite/io/processing_profiler.hpp"
#include "monophonic_voice.hpp"
#include "polyphonic_synth_voice.hpp"

using namespace grafite;
using namespace grafite::io;
using namespace grafite::backend::coremidi;

namespace {

/// Example-local metering on the audio thread; inspect after output stop.
class Meter final : public AudioProcessor {
public:
    explicit Meter(AudioProcessor& inner) : inner_(inner) {}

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

unsigned long integer(const char* value)
{
    std::size_t end = 0;
    const std::string text(value);
    const auto n = std::stoul(text, &end);
    if (end != text.size() || text.empty() || text[0] == '-') {
        throw std::invalid_argument("Invalid integer");
    }
    return n;
}

double ratio(const char* value)
{
    std::size_t end = 0;
    const std::string text(value);
    const auto n = std::stod(text, &end);
    if (end != text.size() || !std::isfinite(n) || n < 0 || n > 1) {
        throw std::invalid_argument("Gain must be in [0,1]");
    }
    return n;
}

dsp::Waveform parse_waveform(const std::string& value)
{
    if (value == "sine") return dsp::Waveform::sine;
    if (value == "triangle") return dsp::Waveform::triangle;
    if (value == "saw") return dsp::Waveform::saw;
    if (value == "square") return dsp::Waveform::square;
    throw std::invalid_argument("Waveform must be sine, triangle, saw or square");
}

double real(const char* value)
{
    std::size_t end = 0;
    const std::string text(value);
    const auto n = std::stod(text, &end);
    if (end != text.size() || !std::isfinite(n)) {
        throw std::invalid_argument("Invalid numeric argument");
    }
    return n;
}

dsp::FilterMode parse_filter(const std::string& value)
{
    if (value == "lp") return dsp::FilterMode::lowpass;
    if (value == "hp") return dsp::FilterMode::highpass;
    if (value == "bp") return dsp::FilterMode::bandpass;
    if (value == "notch") return dsp::FilterMode::notch;
    throw std::invalid_argument("Filter must be lp, hp, bp or notch");
}

examples::Modulation parse_modulation(const std::string& value)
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

}  // namespace

int main(int argc, char** argv)
try {
    using Clock = std::chrono::steady_clock;
    const auto started = Clock::now();
    const auto available = sources();
    const auto enumerated = Clock::now();
    if (argc == 1 || std::string(argv[1]) == "--list") {
        for (std::size_t i = 0; i < available.size(); ++i) {
            std::cout << i << ": " << available[i].name << '\n';
        }
        std::cout << "Usage: " << argv[0]
                  << " SOURCE_INDEX [SECONDS [GAIN [MIDI_CHANNEL_1_TO_16 [WAVEFORM [FILTER [CUTOFF_HZ [Q]]]]]]] [--mod=off|vibrato|tremolo|wah|all|wheel] [--bend=SEMITONES] [--voices=N (1..128)] [--profile]\n";
        return 0;
    }
    std::string mod_name = "off";
    double bend_range = 2;
    unsigned long voices = 0; // omitted: legacy monophonic controller
    bool mod_seen = false, bend_seen = false, voices_seen = false;
    bool profile = false;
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
        } else if (arg == "--profile" && !profile) {
            profile = true;
        } else {
            break;
        }
        --argc;
    }
    const auto modulation = parse_modulation(mod_name);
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
    if (index >= available.size() || !seconds || seconds > 3600 ||
        !channel || channel > 16) {
        throw std::invalid_argument("Invalid source, duration or MIDI channel");
    }

    constexpr double rate = 48000;
    constexpr FrameCount block = 512;
    Graph graph;
    auto in = graph.add_event_input("MIDI");
    auto out = graph.add_audio_output("Stereo", 2);
    dsp::PolyphonicVoiceNode* poly = nullptr;
    if (voices_seen) {
        poly = &examples::connect_polyphonic_voice(graph, in, out, voices,
            static_cast<unsigned>(channel - 1), gain, {}, waveform, filter,
            modulation, bend_range);
    } else {
        examples::connect_monophonic_voice(graph, in, out,
            static_cast<unsigned>(channel - 1), gain, {}, waveform, filter,
            modulation, bend_range);
    }
    Engine engine(std::move(graph).compile({rate, block, 256}));
    ProcessingClock clock(rate);
    EventIngress ingress(engine);
    ingress.attach_clock(clock);
    auto& queue = ingress.add_input(in, 4096);
    TimedMidiInput timed(clock, queue, block * 3);
    EngineAudioProcessor adapter(engine, {}, {out}, &ingress);
    Meter meter(adapter);
    std::optional<ProcessingProfiler> profiler;
    std::optional<ProfiledAudioProcessor> profiled;
    if (profile) {
        profiler.emplace(rate);
        profiled.emplace(meter, *profiler);
    }
    AudioProcessor& processor = profile
        ? static_cast<AudioProcessor&>(*profiled)
        : static_cast<AudioProcessor&>(meter);
    const auto graph_ready = Clock::now();
    CoreAudioOutputBackend audio(processor, rate, block);
    const auto audio_ready = Clock::now();
    audio.start();
    const auto audio_started = Clock::now();
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(2);
    while (!clock.snapshot()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            throw std::runtime_error("No audio processing clock");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // MIDI is destroyed first even if a later control operation fails.
    const auto clock_ready = Clock::now();
    CoreMidiInput midi(available[index].endpoint, timed);
    const auto midi_ready = Clock::now();
    const auto ms = [](auto a, auto b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };
    std::cout << "startup_ms: enumerate=" << ms(started, enumerated)
              << " graph=" << ms(enumerated, graph_ready)
              << " audio_init=" << ms(graph_ready, audio_ready)
              << " audio_start=" << ms(audio_ready, audio_started)
              << " clock_wait=" << ms(audio_started, clock_ready)
              << " midi_connect=" << ms(clock_ready, midi_ready)
              << " total=" << ms(started, midi_ready) << '\n';
    std::cout << "Playing " << available[index].name << ", channel "
              << channel << ", waveform " << shape << ", filter " << filter_name;
    if (filter) std::cout << " " << filter->cutoff << " Hz Q=" << filter->q;
    std::cout << ", modulation " << mod_name << ", bend range " << bend_range
              << " st, gain " << gain;
    if (poly) std::cout << ", voices " << voices << ", per-voice gain "
                        << gain / static_cast<double>(voices);
    else std::cout << ", monophonic legato";
    std::cout << ", " << seconds
              << " seconds. Release all keys before the end.\n" << std::flush;
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    midi.stop();
    // Allow normal lookahead, the default extrapolation limit and ADSR
    // release to elapse before stopping audio. This is not a hard drain
    // guarantee; pending events can remain if audio stops progressing.
    std::this_thread::sleep_for(std::chrono::milliseconds(1250));
    audio.stop();

    const auto s = midi.stats();
    const auto& p = s.packets;
    const auto q = queue.stats();
    const auto a = audio.diagnostics();
    std::cout << "midi_callbacks=" << s.callbacks
              << " busy_callbacks=" << s.busy_callbacks
              << " busy_packets=" << s.busy_packets
              << " packets=" << p.packets << " messages=" << p.messages
              << " accepted=" << p.accepted << " delivered=" << q.delivered
              << " late=" << q.late << " destination_drops=" << q.dropped
              << " fallback_packets=" << p.fallback_packets
              << " invalid=" << p.invalid_message
              << " clock_unavailable=" << p.clock_unavailable
              << " time_range=" << p.timestamp_out_of_range
              << " full=" << p.full << " out_of_order=" << p.out_of_order
              << " malformed=" << p.malformed
              << " sysex_bytes=" << p.skipped_sysex_bytes
              << " orphan_bytes=" << p.orphan_data_bytes
              << " cleanup_errors=" << s.cleanup_errors << '\n';
    std::cout << "audio_callbacks=" << a.callbacks
              << " requested_frames=" << a.requested_frames
              << " dsp_frames=" << engine.frame_position()
              << " invalid_output_callbacks=" << a.invalid_output_callbacks
              << " finite_samples=" << meter.finite
              << " nonfinite_samples=" << meter.nonfinite
              << " rms=" << (meter.finite ?
                  std::sqrt(meter.sum / meter.finite) : 0)
              << " peak=" << meter.peak << '\n';
    if (profiler) {
        const auto t = profiler->summary();
        std::cout << "profile_scope=adapter_and_meter blocks=" << t.blocks
                  << " frames=" << t.frames << " retained=" << t.retained
                  << " mean_us=" << t.mean_us << " max_us=" << t.max_us
                  << " p95_us=" << t.time_us.p95
                  << " p99_us=" << t.time_us.p99
                  << " p999_us=" << t.time_us.p999
                  << " mean_load_pct=" << t.mean_load_pct
                  << " max_load_pct=" << t.max_load_pct
                  << " p99_load_pct=" << t.load_pct.p99
                  << " over_budget=" << t.over_budget << '\n';
    }
    if (poly) {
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
    }
    return s.cleanup_errors || a.invalid_output_callbacks || meter.nonfinite
        ? 1 : 0;
} catch (const std::exception& error) {
    std::cerr << "CoreMIDI synth: " << error.what() << '\n';
    return 1;
}
