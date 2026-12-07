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
#include "grafite/runtime/runtime_host.hpp"
#include "grafite/io/processing_profiler.hpp"
#include "native_synth_common.hpp"

using namespace grafite;
using namespace grafite::io;
using namespace grafite::runtime;
using namespace grafite::backend::coremidi;

using namespace grafite::examples::native_synth;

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
        if (available.empty()) std::cout << "No MIDI input sources available.\n";
        std::cout << "Usage: " << argv[0]
                  << " SOURCE_INDEX [SECONDS [GAIN [MIDI_CHANNEL_1_TO_16 [WAVEFORM [FILTER [CUTOFF_HZ [Q]]]]]]] [--mod=off|vibrato|tremolo|wah|all|wheel] [--bend=SEMITONES] [--voices=N (1..128)] [--profile] [--smooth-ms=MS] [--mix=capacity|sqrt|unity] [--steal-ms=MS] [--reserve=N] [--overlap-ms=MS] [--state] [--cc-map] [--control-demo]\n";
        return 0;
    }
    const auto options = parse_options(argc, argv, available.size());
    const auto& [mod_name, bend_range, voices, voices_seen, profile, output,
                 index, seconds, channel, gain, shape, filter_name, waveform,
                 filter, modulation, smoothing_seconds, mix, steal_seconds, overlap, state, cc_map, control_demo] = options;

    constexpr double rate = 48000;
    constexpr FrameCount block = 512;
    Graph graph;
    auto in = graph.add_event_input("MIDI");
    auto out = graph.add_audio_output("Stereo", 2);
    std::optional<GraphEventInputId> parameter_port;
    if (control_demo) parameter_port = graph.add_event_input("Application control");
    dsp::PolyphonicVoiceNode* poly = nullptr;
    if (voices_seen) {
        poly = &examples::connect_polyphonic_voice(graph, in, out, voices,
            static_cast<unsigned>(channel - 1), gain, {}, waveform, filter,
            modulation, bend_range, parameter_port, smoothing_seconds, mix, steal_seconds, overlap);
    } else {
        examples::connect_monophonic_voice(graph, in, out,
            static_cast<unsigned>(channel - 1), gain, {}, waveform, filter,
            modulation, bend_range, smoothing_seconds);
    }
    if (cc_map) bind_example_cc(*poly, gain);
    if (state) poly->enable_state_publication();
    RuntimeHost host(ExecutionDomain(std::move(graph).compile({rate, block, 256})),
                     {}, {{primary_domain_graph_id, out}});
    const auto& clock = host.clock();
    auto& queue = host.add_event_input({primary_domain_graph_id, in}, 4096);
    TimedMidiInput timed(clock, queue, block * 3);
    std::optional<ControlDemo> demo;
    if (parameter_port) {
        auto& control_queue = host.add_event_input({primary_domain_graph_id, *parameter_port}, 256);
        demo.emplace(poly->parameter_descriptors(dsp::PolyphonicVoiceNode::parameter_input),
                     clock, control_queue, block * 3, gain, filter.has_value());
    }
    auto& adapter = host.processor();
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
    RuntimeSession<CoreAudioOutputBackend> session(host,
        std::make_unique<CoreAudioOutputBackend>(processor, rate, block));
    auto& audio = session.driver();
    const auto audio_ready = Clock::now();
    session.start();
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
                        << gain / dsp::voice_mix_divisor(mix, voices)
                        << ", steal transition " << steal_seconds * 1000 << " ms"
                        << ", reserve " << overlap.reserve_voices
                        << ", overlap " << overlap.release_seconds * 1000 << " ms";
    else std::cout << ", monophonic legato";
    std::cout << ", smoothing " << smoothing_seconds * 1000 << " ms";
    std::cout << ", " << seconds
              << " seconds. Release all keys before the end.\n" << std::flush;
    if (state) {
        const auto finish = Clock::now() + std::chrono::seconds(seconds);
        while (Clock::now() < finish) {
            if (demo) demo->tick();
            report_live_state(*poly);
            std::this_thread::sleep_until(std::min(finish,
                Clock::now() + std::chrono::milliseconds(100)));
        }
    } else {
        std::this_thread::sleep_for(std::chrono::seconds(seconds));
    }
    midi.stop();
    // Allow normal lookahead, the default extrapolation limit and ADSR
    // release to elapse before stopping audio. This is not a hard drain
    // guarantee; pending events can remain if audio stops progressing.
    std::this_thread::sleep_for(std::chrono::milliseconds(1250));
    session.stop();

    const auto s = midi.stats();
    const auto& p = s.packets;
    const auto q = queue.stats();
    const auto a = audio.diagnostics();
    std::cout << "midi_callbacks=" << s.callbacks
              << " busy_callbacks=" << s.busy_callbacks
              << " busy_packets=" << s.busy_packets
              << " closed_callbacks=" << s.closed_callbacks
              << " closed_packets=" << s.closed_packets
              << " packets=" << p.packets << " messages=" << p.messages
              << " accepted=" << p.accepted << " delivered=" << q.delivered
              << " late=" << q.late << " destination_drops=" << q.dropped
              << " fallback_packets=" << p.fallback_packets
              << " invalid=" << p.invalid_message
              << " clock_unavailable=" << p.clock_unavailable
              << " time_range=" << p.timestamp_out_of_range
              << " full=" << p.full << " out_of_order=" << p.out_of_order
              << " timing_adjustments=" << p.timing_adjustments
              << " max_adjustment_frames=" << p.max_adjustment_frames
              << " native_timestamp_regressions=" << p.native_timestamp_regressions
              << " malformed=" << p.malformed
              << " sysex_bytes=" << p.skipped_sysex_bytes
              << " orphan_bytes=" << p.orphan_data_bytes
              << " cleanup_errors=" << s.cleanup_errors << '\n';
    std::cout << "audio_callbacks=" << a.callbacks
              << " requested_frames=" << a.requested_frames
              << " dsp_frames=" << host.stopped_frame_position()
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
    const bool voices_idle = report_voices(poly);
    const bool control_ok = !demo || demo->report();
    return !control_ok || !voices_idle || s.cleanup_errors || a.invalid_output_callbacks || meter.nonfinite
        ? 1 : 0;
} catch (const std::exception& error) {
    std::cerr << "CoreMIDI synth: " << error.what() << '\n';
    return 1;
}
