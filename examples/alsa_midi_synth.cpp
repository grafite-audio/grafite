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

#include "grafite/backend/alsa/alsa_playback.hpp"
#include "grafite/backend/alsa/alsa_midi_input.hpp"
#include "grafite/runtime/runtime_host.hpp"
#include "grafite/io/processing_profiler.hpp"
#include "native_synth_common.hpp"
#include "synth_trace.hpp"

using namespace grafite;
using namespace grafite::io;
using namespace grafite::runtime;
using namespace grafite::backend::alsa;
using namespace grafite::io::alsa;

using namespace grafite::examples::native_synth;

int main(int argc, char** argv)
try {
    using Clock = std::chrono::steady_clock;
    const auto started = Clock::now();
    const auto available = midi_sources();
    const auto enumerated = Clock::now();
    if (argc == 1 || std::string(argv[1]) == "--list") {
        for (std::size_t i = 0; i < available.size(); ++i) {
            std::cout << i << ": " << available[i].address.client << ":"
                      << available[i].address.port << " " << available[i].name << '\n';
        }
        if (available.empty()) std::cout << "No MIDI input sources available.\n";
        std::cout << "Usage: " << argv[0]
                  << " SOURCE_INDEX [SECONDS [GAIN [MIDI_CHANNEL_1_TO_16 [WAVEFORM [FILTER [CUTOFF_HZ [Q]]]]]]] [--mod=off|vibrato|tremolo|wah|all|wheel] [--bend=SEMITONES] [--voices=N (1..128)] [--profile] [--smooth-ms=MS] [--mix=capacity|sqrt|unity] [--steal-ms=MS] [--reserve=N] [--overlap-ms=MS] [--state] [--cc-map] [--control-demo] [--output=PCM] [--trace=PREFIX (last option)]\n";
        return 0;
    }
    std::string trace_prefix;
    if (argc > 1 && std::string(argv[argc - 1]).starts_with("--trace=")) {
        trace_prefix = std::string(argv[--argc]).substr(8);
        if (trace_prefix.empty())
            throw std::invalid_argument("Empty trace prefix");
    }
    const auto options = parse_options(argc, argv, available.size(), true);
    if (!trace_prefix.empty() && options.seconds > 120)
        throw std::invalid_argument("Trace limited to 120 seconds");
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
    std::array<GraphAudioOutputId, 4> cv_ids{};
    if (voices_seen) {
        poly = &examples::connect_polyphonic_voice(graph, in, out, voices,
            static_cast<unsigned>(channel - 1), gain, {}, waveform, filter,
            modulation, bend_range, parameter_port, smoothing_seconds, mix, steal_seconds, overlap);
    } else {
        const auto voice = examples::connect_monophonic_voice(graph, in, out,
            static_cast<unsigned>(channel - 1), gain, {}, waveform, filter,
            modulation, bend_range, smoothing_seconds);
        cv_ids[0] = graph.add_audio_output("Diagnostic pitch", 1);
        cv_ids[1] = graph.add_audio_output("Diagnostic gate", 1);
        cv_ids[2] = graph.add_audio_output("Diagnostic envelope", 1);
        cv_ids[3] = graph.add_audio_output("Diagnostic idle", 1);
        graph.connect(voice.notes, AudioOutputIndex{0}, cv_ids[0]);
        graph.connect(voice.notes, AudioOutputIndex{1}, cv_ids[1]);
        graph.connect(voice.envelope, AudioOutputIndex{0}, cv_ids[2]);
        graph.connect(voice.envelope, AudioOutputIndex{1}, cv_ids[3]);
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
    std::array<ConstAudioBufferView, 4> controls{};
    if (!poly)
        for (unsigned i = 0; i < controls.size(); ++i)
            controls[i] = host.diagnostic_audio({primary_domain_graph_id, cv_ids[i]});
    examples::SynthTrace trace(adapter, host.diagnostic_events({primary_domain_graph_id, in}),
        controls, !poly, static_cast<FrameCount>((seconds + 3) * rate),
        !trace_prefix.empty());
    Meter meter(trace);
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
    PcmConfig config;
    config.device = output;
    config.sample_rate = static_cast<unsigned>(rate);
    config.period_frames = block;
    config.buffer_frames = 4 * block;
    // Reserve finite playback for startup and release; drain naturally.
    constexpr unsigned reserve_seconds = 3;
    const auto total_frames = static_cast<FrameIndex>(seconds +
        reserve_seconds) * config.sample_rate;
    RuntimeSession<AlsaPlayback> session(host,
        std::make_unique<AlsaPlayback>(config, processor, block, total_frames));
    auto& audio = session.driver();
    const auto audio_ready = Clock::now();
    session.start();
    const auto audio_started = Clock::now();
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(2);
    while (!clock.snapshot()) {
        if (audio.transfer_finished() || Clock::now() >= deadline) {
            throw std::runtime_error("No audio processing clock");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // Let the initial PCM fill settle before admitting MIDI events.
    // This is a conservative example delay, not a measured latency.
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    if (audio.transfer_finished()) {
        throw std::runtime_error("PCM ended before MIDI connection");
    }
    const auto clock_ready = Clock::now();
    AlsaMidiInput midi(available[index].address, timed);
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
    std::cout << "PCM device=" << audio.config().device
              << " rate=" << audio.config().sample_rate
              << " period=" << audio.config().period_frames
              << " buffer=" << audio.config().buffer_frames
              << " lead_frames=" << block * 3 << '\n';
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
    const auto finish = Clock::now() + std::chrono::seconds(seconds);
    auto next_state = Clock::now();
    while (Clock::now() < finish && !audio.transfer_finished()) {
        if (demo) demo->tick();
        if (state && Clock::now() >= next_state) {
            report_live_state(*poly);
            next_state = Clock::now() + std::chrono::milliseconds(100);
        }
        std::this_thread::sleep_until(std::min(finish,
            Clock::now() + std::chrono::milliseconds(10)));
    }
    const bool session_completed = !audio.transfer_finished();
    midi.stop();
    // Read only the published clock, never the running Engine state.
    auto tail_start = clock.snapshot();
    for (unsigned i = 0; !tail_start && i < 10; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        tail_start = clock.snapshot();
    }
    session.wait();

    const auto s = midi.stats();
    const auto q = queue.stats();
    const auto a = audio.diagnostics();
    const auto tail_frames = tail_start &&
        a.processed_frames >= tail_start->frame
        ? a.processed_frames - tail_start->frame : FrameIndex{0};
    std::cout << "received=" << s.received
              << " unsupported=" << s.unsupported
              << " foreign=" << s.foreign
              << " arrival_timestamps=" << s.arrival_timestamps
              << " accepted=" << s.accepted << " delivered=" << q.delivered
              << " late=" << q.late << " destination_drops=" << q.dropped
              << " invalid=" << s.invalid
              << " clock_unavailable=" << s.clock_unavailable
              << " time_range=" << s.time_range
              << " full=" << s.full << " out_of_order=" << s.out_of_order
              << " timing_adjustments=" << s.timing_adjustments
              << " max_adjustment_frames=" << s.max_adjustment_frames
              << " last_rejected_status=" << s.last_rejected_status
              << " last_rejected_data1=" << s.last_rejected_data1
              << " last_rejected_data2=" << s.last_rejected_data2
              << " overruns=" << s.overruns << " error=" << s.error
              << " cleanup_errors=" << s.cleanup_errors << '\n';
    std::cout << "requested_frames=" << a.requested_frames
              << " processed_frames=" << a.processed_frames
              << " written_frames=" << a.written_frames
              << " dsp_frames=" << host.stopped_frame_position()
              << " xruns=" << a.xruns << " recoveries=" << a.recoveries
              << " pcm_error=" << a.error
              << " pcm_cleanup_error=" << a.cleanup_error
              << " drained=" << a.drained << " cancelled=" << a.cancelled
              << " session_completed=" << session_completed
              << " tail_frames_from_anchor=" << tail_frames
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
    if (!trace_prefix.empty()) {
        trace.write(trace_prefix, static_cast<unsigned>(rate));
        std::cout << "trace_prefix=" << trace_prefix
                  << " trace_dropped=" << trace.dropped << '\n';
    }
    if (!poly)
        std::cout << "mono_pitch_hz=" << trace.final_pitch
                  << " mono_gate=" << trace.final_gate
                  << " mono_envelope=" << trace.final_envelope
                  << " mono_idle=" << trace.final_idle
                  << " final_block_peak=" << trace.last_peak << '\n';
    const bool voices_idle = report_voices(poly) && trace.mono_idle();
    // Last anchor is the start of a block; reserve an extra block
    // above the 1.25 s nominal tail to cover that observation offset.
    const auto minimum_tail = static_cast<FrameIndex>(rate * 1.25) + block;
    const bool midi_ok = s.accepted > 0 && s.accepted == q.delivered &&
        !s.invalid && !s.clock_unavailable && !s.time_range && !s.full &&
        !s.out_of_order && !s.overruns && !s.error && !s.cleanup_errors &&
        !q.late && !q.dropped;
    const bool audio_ok = session_completed && tail_frames >= minimum_tail &&
        a.drained && !a.cancelled && !a.error && !a.cleanup_error &&
        !a.xruns && !a.recoveries && !meter.nonfinite && meter.sum > 0 &&
        a.requested_frames == total_frames &&
        a.processed_frames == a.requested_frames &&
        a.written_frames == a.processed_frames &&
        host.stopped_frame_position() == a.processed_frames &&
        meter.finite == 2 * a.processed_frames;
    std::cout << "MIDI " << (midi_ok ? "PASS" : "FAIL")
              << " AUDIO " << (audio_ok ? "PASS" : "FAIL")
              << " VOICES " << (voices_idle ? "PASS" : "FAIL") << '\n';
    const bool control_ok = !demo || demo->report();
    return midi_ok && audio_ok && voices_idle && control_ok && !trace.dropped ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << "ALSA MIDI synth: " << error.what() << '\n';
    return 1;
}
