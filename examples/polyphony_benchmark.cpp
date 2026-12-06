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

#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>

#include "grafite/io/engine_audio_processor.hpp"
#include "grafite/io/processing_profiler.hpp"
#include "polyphonic_synth_voice.hpp"

using namespace grafite;
using namespace grafite::io;
using namespace grafite::dsp;
using event::MidiEvent;

namespace {

unsigned long integer(const char* arg, unsigned long minimum,
                      unsigned long maximum)
{
    const std::string text(arg);
    std::size_t end = 0;
    if (text.empty() || text[0] == '-') throw std::invalid_argument("integer");
    const auto value = std::stoul(text, &end);
    if (end != text.size() || value < minimum || value > maximum) {
        throw std::invalid_argument("Argument out of range");
    }
    return value;
}

void run(std::size_t voices, bool complex, bool traffic, std::size_t blocks,
         FrameCount frames, double rate, double steal_seconds,
         VoiceOverlapSpec overlap)
{
    Graph graph;
    const auto midi = graph.add_event_input("MIDI");
    const auto output = graph.add_audio_output("Stereo", 2);
    std::optional<SvfSpec> filter;
    if (complex) filter = SvfSpec{FilterMode::lowpass, 1000, 0.707};
    auto& poly = examples::connect_polyphonic_voice(graph, midi, output,
        voices, 0, 0.1, {}, complex ? Waveform::saw : Waveform::sine,
        filter, complex ? examples::Modulation::all : examples::Modulation::off,
        2, std::nullopt, 0.005, VoiceMix::capacity, steal_seconds, overlap);
    Engine engine(std::move(graph).compile({rate, frames, 256}));
    EngineAudioProcessor adapter(engine, {}, {output});
    ProcessingProfiler profiler(rate, blocks);
    ProfiledAudioProcessor measured(adapter, profiler);
    AudioBuffer destination(2, frames);
    std::array<AudioBufferView, 1> outputs{destination.view()};
    const auto pitch = [](std::size_t i) { return 36 + i % 48; };
    const auto push = [&](event::Event e) {
        if (!engine.event_input_buffer(midi).push(e)) {
            throw std::runtime_error("Benchmark event buffer full");
        }
    };
    engine.clear_event_inputs();
    for (std::size_t i = 0; i < voices; ++i) {
        push(MidiEvent::make(0, 0x90, pitch(i), 100));
    }
    // Warm up outside the timed interval, including initial voice resets.
    adapter.process({}, outputs, frames);
    engine.clear_event_inputs();
    for (unsigned i = 0; i < 16; ++i) adapter.process({}, outputs, frames);

    double energy = 0;
    for (std::size_t i = 0; i < blocks; ++i) {
        engine.clear_event_inputs();
        if (traffic) {
            // Rotate the oldest assignment; a same-pitch stale Note Off
            // must consume debt, leaving every slot active.
            const auto note = pitch(i % voices);
            push(MidiEvent::make(0, 0x90, note, 100));
            push(MidiEvent::make(0, 0x80, note, 0));
            for (unsigned j = 1; j <= 8; ++j) {
                push(MidiEvent::make(frames * j / 9, 0xe0,
                    (i + j) % 128, 60 + (i + j) % 9));
            }
        }
        measured.process({}, outputs, frames);
        // Keep validation and energy accumulation outside timed processing.
        for (FrameCount j = 0; j < frames; ++j) {
            const auto x = destination(0, j);
            if (!std::isfinite(x) || !std::isfinite(destination(1, j))) {
                throw std::runtime_error("Nonfinite benchmark output");
            }
            energy += static_cast<double>(x) * x;
        }
    }
    const auto s = poly.allocator().stats();
    for (std::size_t i = 0; i < voices; ++i) {
        if (poly.allocator().voice(i).phase != VoicePhase::active) {
            throw std::runtime_error("Benchmark failed to sustain saturation");
        }
    }
    if (s.peak_active != voices || s.steals != (traffic ? blocks : 0) ||
        s.stale_note_offs != (traffic ? blocks : 0) ||
        s.rejected_note_ons || poly.allocator().pending_stolen_notes() ||
        !(energy > 0)) {
        throw std::runtime_error("Unexpected benchmark voice lifecycle");
    }
    if (poly.overlap_transitions() + poly.steal_transitions() !=
        (traffic && steal_seconds > 0 ? blocks : 0) ||
        poly.peak_tails() > overlap.reserve_voices ||
        (overlap.reserve_voices && poly.overlap_fallbacks() != poly.steal_transitions())) {
        throw std::runtime_error("Unexpected benchmark transition counts");
    }
    const auto t = profiler.summary();
    std::cout << voices << ',' << (complex ? "full" : "simple") << ','
              << (traffic ? "traffic" : "held") << ',' << rate << ','
              << frames << ',' << t.blocks << ',' << t.retained << ','
              << t.mean_us << ',' << t.time_us.p95 << ',' << t.time_us.p99
              << ',' << t.time_us.p999 << ',' << t.max_us << ','
              << t.mean_load_pct << ',' << t.load_pct.p99 << ','
              << t.max_load_pct << ',' << t.over_budget << ','
              << s.peak_active << ',' << s.steals << ','
              << std::sqrt(energy / (blocks * frames)) << ','
              << steal_seconds * 1000 << ',' << poly.steal_transitions() << ','
              << overlap.reserve_voices << ',' << overlap.release_seconds * 1000 << ','
              << poly.overlap_transitions() << ',' << poly.overlap_fallbacks() << ','
              << poly.peak_tails() << '\n' << std::flush;
}

}  // namespace

int main(int argc, char** argv)
try {
    if (argc > 7) throw std::invalid_argument(
        "Usage: grafite_polyphony_benchmark [BLOCKS [FRAMES [RATE [STEAL_MS [RESERVE [OVERLAP_MS]]]]]]");
    const auto blocks = argc > 1 ? integer(argv[1], 1, 100000) : 1000;
    const auto frames = argc > 2 ? integer(argv[2], 16, 4096) : 512;
    const auto rate = argc > 3 ? integer(argv[3], 8000, 192000) : 48000;
    const auto steal_ms = argc > 4 ? integer(argv[4], 0, 100) : 3;
    const auto reserve = argc > 5 ? integer(argv[5], 0, 32) : 0;
    const auto overlap_ms = argc > 6 ? integer(argv[6], 1, 100) : 10;
    if (reserve && !steal_ms) throw std::invalid_argument("Reserve requires fallback");
    const VoiceOverlapSpec overlap{reserve, overlap_ms / 1000.0};
    std::cout << std::fixed << std::setprecision(6)
              << "voices,preset,workload,rate,frames,blocks,retained,"
              << "mean_us,p95_us,p99_us,p999_us,max_us,mean_load_pct,"
              << "p99_load_pct,max_load_pct,over_budget,peak_active,steals,rms,steal_ms,steal_transitions,reserve,overlap_ms,"
              << "overlap_transitions,overlap_fallbacks,peak_tails\n";
    for (bool complex : {false, true}) {
        for (bool traffic : {false, true}) {
            for (std::size_t voices : {1, 2, 4, 8, 16, 32, 64, 128}) {
                run(voices, complex, traffic, blocks, frames, rate, steal_ms / 1000.0, overlap);
            }
        }
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << "Polyphony benchmark: " << e.what() << '\n';
    return 1;
}
