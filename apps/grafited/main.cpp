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

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <csignal>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>

#include "grafite/runtime/runtime_host.hpp"
#include "grafite/io/timed_midi_input.hpp"
#include "native_synth_common.hpp"
#include "null_driver.hpp"

#ifdef GRAFITED_COREAUDIO
#include "grafite/backend/coreaudio/coreaudio_output_backend.hpp"
#endif
#ifdef GRAFITED_COREMIDI
#include "grafite/backend/coremidi/coremidi_input.hpp"
#endif
#ifdef GRAFITED_ALSA
#include "grafite/backend/alsa/alsa_playback.hpp"
#include "grafite/backend/alsa/alsa_midi_input.hpp"
#endif

namespace {

using namespace grafite;
using namespace grafite::runtime;
using namespace grafite::io;
using namespace grafite::examples;
using namespace grafite::examples::native_synth;
using grafite::daemon::NullDriver;
using Clock = std::chrono::steady_clock;

constexpr double rate = 48000;
constexpr FrameCount block = 512;
static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> interrupted{false};

void handle_signal(int) noexcept
{
    interrupted.store(true, std::memory_order_relaxed);
}

bool stopping() noexcept
{
    return interrupted.load(std::memory_order_relaxed);
}

struct Options {
#ifdef GRAFITED_COREAUDIO
    std::string backend = "coreaudio";
#elif defined(GRAFITED_ALSA)
    std::string backend = "alsa";
#else
    std::string backend;
#endif
    std::string pcm = "default";
    std::optional<unsigned> midi;
    unsigned seconds = 0, voices = 8, channel = 1, reserve = 2;
    double gain = 0.1;
    bool demo = false, state = false, cc_map = false, list_midi = false;
};

unsigned number(const std::string& value, unsigned lo, unsigned hi)
{
    unsigned n = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), n);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size() ||
        n < lo || n > hi)
        throw std::invalid_argument("Invalid integer: " + value);
    return n;
}

bool supported(const std::string& name)
{
    if (name == "null") return true;
#ifdef GRAFITED_COREAUDIO
    if (name == "coreaudio") return true;
#endif
#ifdef GRAFITED_ALSA
    if (name == "alsa") return true;
#endif
    return false;
}

Options parse(int argc, char** argv)
{
    Options o;
    std::set<std::string> seen;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        const auto eq = arg.find('=');
        const auto key = arg.substr(0, eq);
        const auto value = eq == std::string::npos ? std::string{} : arg.substr(eq + 1);
        if (!seen.insert(key).second)
            throw std::invalid_argument("Duplicate option: " + key);
        if (arg == "--demo") o.demo = true;
        else if (arg == "--state") o.state = true;
        else if (arg == "--cc-map") o.cc_map = true;
        else if (arg == "--list-midi") o.list_midi = true;
        else if (key == "--backend" && !value.empty()) o.backend = value;
        else if (key == "--pcm" && !value.empty()) o.pcm = value;
        else if (key == "--seconds") o.seconds = number(value, 1, 86400);
        else if (key == "--voices") o.voices = number(value, 1, 128);
        else if (key == "--reserve") o.reserve = number(value, 0, 32);
        else if (key == "--channel") o.channel = number(value, 1, 16);
        else if (key == "--midi") o.midi = number(value, 0, 65535);
        else if (key == "--gain") o.gain = ratio(value.c_str());
        else throw std::invalid_argument("Unknown or incomplete option: " + arg);
    }
    if (!supported(o.backend))
        throw std::invalid_argument("No selected/compiled backend; choose --backend=null explicitly for silent testing");
    if (seen.count("--pcm") && o.backend != "alsa")
        throw std::invalid_argument("--pcm requires ALSA");
    if (o.backend == "alsa" && o.pcm == "null")
        throw std::invalid_argument("Use --backend=null for paced silent testing; ALSA null is unpaced");
    if (o.midi && o.demo)
        throw std::invalid_argument("--demo and --midi are exclusive producers");
    if (o.list_midi && (o.midi || o.demo))
        throw std::invalid_argument("--list-midi cannot start a session");
    if (o.backend == "null" && (o.midi || o.list_midi))
        throw std::invalid_argument("Null backend has no physical MIDI selection");
#ifndef GRAFITED_COREMIDI
    if (o.backend == "coreaudio" && (o.midi || o.list_midi))
        throw std::invalid_argument("CoreMIDI not compiled");
#endif
    return o;
}

void usage()
{
    std::cout << "grafited [--backend=null"
#ifdef GRAFITED_COREAUDIO
              << "|coreaudio"
#endif
#ifdef GRAFITED_ALSA
              << "|alsa"
#endif
              << "] [--midi=INDEX | --demo] [--channel=1..16]\n"
                 "         [--voices=1..128] [--reserve=0..32] [--gain=0..1]\n"
                 "         [--seconds=N] [--state] [--cc-map] [--pcm=NAME]\n"
                 "grafited --list-midi [--backend=BACKEND]\n"
                 "grafited --self-test\n"
                 "Foreground service; Ctrl-C/SIGTERM stops it. No network listener yet.\n";
}

// First predefined instrument. Reuse the validated example factory;
// no daemon or instrument dependency enters the portable RuntimeHost.
class SynthRuntime {
public:
    explicit SynthRuntime(const Options& o)
    {
        Graph graph;
        const auto midi = graph.add_event_input("MIDI");
        const auto control = graph.add_event_input("Parameters");
        const auto output = graph.add_audio_output("Stereo", 2);
        poly_ = &connect_polyphonic_voice(graph, midi, output, o.voices,
            o.channel - 1, o.gain, {}, dsp::Waveform::saw,
            dsp::SvfSpec{dsp::FilterMode::lowpass, 1000, 0.707},
            Modulation::all, 2, control, 0.005, dsp::VoiceMix::root_capacity,
            0.003, dsp::VoiceOverlapSpec{o.reserve, 0.010});
        if (o.cc_map) bind_example_cc(*poly_, o.gain);
        poly_->enable_state_publication();
        host = std::make_unique<RuntimeHost>(
            ExecutionDomain(std::move(graph).compile({rate, block, 256})),
            std::vector<DomainAudioInputAddress>{},
            std::vector<DomainAudioOutputAddress>{{primary_domain_graph_id, output}});
        midi_ = &host->add_event_input({primary_domain_graph_id, midi}, 4096);
        parameters_ = &host->add_event_input({primary_domain_graph_id, control}, 256);
        timed = std::make_unique<TimedMidiInput>(host->clock(), *midi_, block * 3);
        input_ = std::make_unique<ParameterInput>(
            poly_->parameter_descriptors(dsp::PolyphonicVoiceNode::parameter_input),
            host->clock(), *parameters_, block * 3);
    }

    void schedule_demo(unsigned channel, double gain)
    {
        const auto send = [&](FrameIndex frame, unsigned status, unsigned note,
                              unsigned velocity) {
            if (midi_->submit(frame, event::MidiEvent::make(
                    0, status | (channel - 1), note, velocity)) !=
                event::SubmitResult::accepted)
                throw std::runtime_error("Cannot queue demo MIDI");
        };
        send(0, 0x90, 60, 100);
        send(6000, 0x90, 64, 90);
        send(24000, 0x80, 60, 0);
        send(24000, 0x80, 64, 0);
        if (input_->submit_frame(12000, filter_cutoff_id, 3000) !=
                ParameterSubmitResult::accepted ||
            input_->submit_frame(18000, dsp::PolyphonicVoiceNode::master_gain_id,
                                 gain * 0.5) != ParameterSubmitResult::accepted)
            throw std::runtime_error("Cannot queue demo parameters");
    }

    const dsp::PolyphonicState& state() { return *poly_->read_state(); }
    void report_state() { report_live_state(*poly_); }
    auto midi_stats() const { return midi_->stats(); }
    auto parameter_stats() const { return parameters_->stats(); }

    std::unique_ptr<RuntimeHost> host;
    std::unique_ptr<TimedMidiInput> timed;

private:
    dsp::PolyphonicVoiceNode* poly_ = nullptr;
    event::ScheduledEventQueue* midi_ = nullptr;
    event::ScheduledEventQueue* parameters_ = nullptr;
    std::unique_ptr<ParameterInput> input_;
};

int self_test()
{
    Options o;
    SynthRuntime synth(o);
    synth.schedule_demo(o.channel, o.gain);
    Meter meter(synth.host->processor());
    RuntimeSession<NullDriver> session(*synth.host,
        std::make_unique<NullDriver>(meter, 2, block, rate, false));
    session.start();
    constexpr FrameIndex frames = 48000;
    for (FrameIndex pos = 0; pos < frames;) {
        const auto n = static_cast<FrameCount>(
            std::min<FrameIndex>(block, frames - pos));
        session.driver().render(n);
        pos += n;
    }
    session.stop();
    const auto& state = synth.state();
    const auto m = synth.midi_stats();
    const auto p = synth.parameter_stats();
    const auto out = session.driver().output();
    bool quiet = true;
    const auto last = frames % block;
    for (ChannelCount ch = 0; ch < out.channels(); ++ch)
        for (FrameCount i = 0; i < last; ++i)
            quiet = quiet && out(ch, i) == 0;
    const bool idle = std::all_of(state.voices.begin(), state.voices.end(),
        [](const auto& voice) { return voice.phase == dsp::VoicePhase::idle; });
    const auto target = [&](ParameterId id, double value) {
        return std::any_of(state.parameters.begin(), state.parameters.end(),
            [&](const auto& x) { return x.id == id && x.target == value; });
    };
    if (synth.host->stopped_frame_position() != frames ||
        state.frame_end != frames || !idle || state.active_tails ||
        state.pending_transitions || state.stolen_debt ||
        !target(filter_cutoff_id, 3000) ||
        !target(dsp::PolyphonicVoiceNode::master_gain_id, o.gain * 0.5) ||
        meter.finite != 2 * frames || meter.nonfinite || !meter.sum || !quiet ||
        m.delivered != 4 || p.delivered != 2 || m.late || m.dropped ||
        p.late || p.dropped)
        throw std::runtime_error("grafited offline self-test failed");
    std::cout << "grafited self-test PASS frames=" << frames
              << " midi_delivered=" << m.delivered
              << " parameter_delivered=" << p.delivered
              << " peak=" << meter.peak << " final_idle=1\n";
    return 0;
}

struct NoMidi { void stop() noexcept {} };

template <typename Driver, typename OpenMidi, typename Finished, typename Report>
int run_live(const Options& o, SynthRuntime& synth, Meter& meter,
             std::unique_ptr<Driver> driver, OpenMidi open_midi,
             Finished finished, Report report)
{
    RuntimeSession<Driver> session(*synth.host, std::move(driver));
    session.start();
    const auto deadline = Clock::now() + std::chrono::seconds(2);
    while (!synth.host->clock().snapshot() && !stopping()) {
        if (finished(session.driver()) || Clock::now() >= deadline)
            throw std::runtime_error("No processing clock");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    // MIDI source lifetime ends before the session/host even on exceptions.
    auto midi = stopping() ? decltype(open_midi()){} : open_midi();
    const auto started = Clock::now();
    auto next = started;
    bool healthy = true;
    std::cout << "grafited ready backend=" << o.backend << " voices=" << o.voices
              << " rate=" << rate << " block=" << block
              << " midi=" << (o.midi ? "physical" : o.demo ? "demo" : "none")
              << std::endl;
    while (!stopping() &&
           (!o.seconds || Clock::now() - started < std::chrono::seconds(o.seconds))) {
        if (finished(session.driver())) { healthy = false; break; }
        const auto anchor = synth.host->clock().snapshot();
        if (anchor && monotonic_now() - anchor->host_time > 2000000000LL) {
            healthy = false;
            std::cerr << "Processing clock stalled\n";
            break;
        }
        if (o.state && Clock::now() >= next) {
            synth.report_state();
            next = Clock::now() + std::chrono::seconds(1);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (midi) midi->stop();
    session.stop();
    healthy = report(session.driver(), midi.get()) && healthy;
    const auto m = synth.midi_stats();
    const auto p = synth.parameter_stats();
    std::cout << "grafited stopped frames=" << synth.host->stopped_frame_position()
              << " midi_delivered=" << m.delivered << " midi_late=" << m.late
              << " midi_dropped=" << m.dropped << " parameter_delivered=" << p.delivered
              << " parameter_late=" << p.late << " parameter_dropped=" << p.dropped
              << " nonfinite=" << meter.nonfinite << " peak=" << meter.peak
              << " healthy=" << healthy << '\n';
    // Shutdown stops playback immediately: scheduled future events need not
    // drain, and live keys need not be released. No false all-idle guarantee.
    return healthy && !meter.nonfinite && !m.dropped && !p.dropped ? 0 : 1;
}

int launch(const Options& o)
{
    if (std::signal(SIGINT, handle_signal) == SIG_ERR ||
        std::signal(SIGTERM, handle_signal) == SIG_ERR)
        throw std::runtime_error("Cannot install shutdown handlers");
    SynthRuntime synth(o);
    if (o.demo) synth.schedule_demo(o.channel, o.gain);
    Meter meter(synth.host->processor());
    if (o.backend == "null") {
        return run_live(o, synth, meter,
            std::make_unique<NullDriver>(meter, 2, block, rate),
            [] { return std::unique_ptr<NoMidi>{}; },
            [](const auto&) { return false; },
            [](const auto&, const auto*) { return true; });
    }
#ifdef GRAFITED_COREAUDIO
    if (o.backend == "coreaudio") {
#ifdef GRAFITED_COREMIDI
        using Midi = backend::coremidi::CoreMidiInput;
        const auto open_midi = [&]() -> std::unique_ptr<Midi> {
            if (!o.midi) return {};
            const auto available = backend::coremidi::sources();
            if (*o.midi >= available.size())
                throw std::invalid_argument("Invalid CoreMIDI source index");
            return std::make_unique<Midi>(available[*o.midi].endpoint, *synth.timed);
        };
        const auto report = [](const CoreAudioOutputBackend& d, const Midi* m) {
            const auto a = d.diagnostics();
            if (m) {
                const auto s = m->stats();
                std::cout << "midi_accepted=" << s.packets.accepted
                          << " midi_full=" << s.packets.full
                          << " midi_out_of_order=" << s.packets.out_of_order
                          << " midi_cleanup_errors=" << s.cleanup_errors << '\n';
                if (s.cleanup_errors || s.packets.full || s.packets.out_of_order)
                    return false;
            }
            return !a.invalid_output_callbacks;
        };
#else
        const auto open_midi = [] { return std::unique_ptr<NoMidi>{}; };
        const auto report = [](const CoreAudioOutputBackend& d, const NoMidi*) {
            return !d.diagnostics().invalid_output_callbacks;
        };
#endif
        return run_live(o, synth, meter,
            std::make_unique<CoreAudioOutputBackend>(meter, rate, block),
            open_midi, [](const auto&) { return false; }, report);
    }
#endif
#ifdef GRAFITED_ALSA
    if (o.backend == "alsa") {
        using Midi = backend::alsa::AlsaMidiInput;
        io::alsa::PcmConfig config;
        config.device = o.pcm;
        config.sample_rate = static_cast<unsigned>(rate);
        config.period_frames = block;
        config.buffer_frames = 4 * block;
        const auto open_midi = [&]() -> std::unique_ptr<Midi> {
            if (!o.midi) return {};
            const auto available = backend::alsa::midi_sources();
            if (*o.midi >= available.size())
                throw std::invalid_argument("Invalid ALSA MIDI source index");
            return std::make_unique<Midi>(available[*o.midi].address, *synth.timed);
        };
        return run_live(o, synth, meter,
            std::make_unique<io::alsa::AlsaPlayback>(config, meter, block, std::nullopt),
            open_midi, [](const auto& d) { return d.transfer_finished(); },
            [](const auto& d, const Midi* m) {
                const auto a = d.diagnostics();
                std::cout << "alsa_xruns=" << a.xruns << " alsa_error=" << a.error
                          << " alsa_cleanup_error=" << a.cleanup_error << '\n';
                if (m) {
                    const auto s = m->stats();
                    std::cout << "midi_accepted=" << s.accepted
                              << " midi_full=" << s.full
                              << " midi_out_of_order=" << s.out_of_order
                              << " midi_error=" << s.error << '\n';
                    if (s.error || s.cleanup_errors || s.full || s.out_of_order)
                        return false;
                }
                return !a.error && !a.cleanup_error;
            });
    }
#endif
    throw std::logic_error("Backend unavailable");
}

void list_midi(const Options& o)
{
#ifdef GRAFITED_COREMIDI
    if (o.backend == "coreaudio") {
        const auto sources = backend::coremidi::sources();
        for (std::size_t i = 0; i < sources.size(); ++i)
            std::cout << i << ": " << sources[i].name << '\n';
        return;
    }
#endif
#ifdef GRAFITED_ALSA
    if (o.backend == "alsa") {
        const auto sources = backend::alsa::midi_sources();
        for (std::size_t i = 0; i < sources.size(); ++i)
            std::cout << i << ": " << sources[i].name << '\n';
        return;
    }
#endif
    throw std::invalid_argument("MIDI enumeration unavailable");
}

}  // namespace

int main(int argc, char** argv)
try {
    if (argc == 2 && std::string(argv[1]) == "--help") { usage(); return 0; }
    if (argc == 2 && std::string(argv[1]) == "--self-test") return self_test();
    const auto options = parse(argc, argv);
    if (options.list_midi) { list_midi(options); return 0; }
    return launch(options);
} catch (const std::exception& e) {
    std::cerr << "grafited: " << e.what() << '\n';
    return 1;
}
