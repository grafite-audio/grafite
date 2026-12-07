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
#include <cstdlib>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string_view>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>

#include "grafite/runtime/runtime_definition.hpp"
#include "grafite/dsp/builtin_modules.hpp"
#include "grafite/io/timed_midi_input.hpp"
#include "grafite/io/output_protection_processor.hpp"
#include "native_synth_common.hpp"
#include "null_driver.hpp"
#ifdef GRAFITED_LOCAL_HTTP
#include "local_http.hpp"
#include "web_assets.hpp"
#endif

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
    std::optional<unsigned> midi, listen;
    unsigned seconds = 0, voices = 8, channel = 1, reserve = 2;
    unsigned instruments = 1;
    double gain = 0.1;
    bool demo = false, state = false, cc_map = false, list_midi = false;
    bool protect_output = true;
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
        else if (key == "--output-protection" && (value == "on" || value == "off"))
            o.protect_output = value == "on";
        else if (key == "--backend" && !value.empty()) o.backend = value;
        else if (key == "--pcm" && !value.empty()) o.pcm = value;
        else if (key == "--seconds") o.seconds = number(value, 1, 86400);
        else if (key == "--instruments") o.instruments = number(value, 1, 4);
        else if (key == "--voices") o.voices = number(value, 1, 128);
        else if (key == "--reserve") o.reserve = number(value, 0, 32);
        else if (key == "--channel") o.channel = number(value, 1, 16);
        else if (key == "--listen") o.listen = number(value, 0, 65535);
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
    if (o.instruments > 1 && (!o.listen || o.demo))
        throw std::invalid_argument("Multiple instruments require --listen and no --demo");
    if (o.midi && o.demo)
        throw std::invalid_argument("--demo and --midi are exclusive producers");
    if (o.list_midi && (o.midi || o.demo || o.listen))
        throw std::invalid_argument("--list-midi cannot start a session");
    if (o.backend == "null" && (o.midi || o.list_midi))
        throw std::invalid_argument("Null backend has no physical MIDI selection");
#ifndef GRAFITED_COREMIDI
    if (o.backend == "coreaudio" && (o.midi || o.list_midi))
        throw std::invalid_argument("CoreMIDI not compiled");
#endif
#ifndef GRAFITED_LOCAL_HTTP
    if (o.listen) throw std::invalid_argument("Local HTTP not compiled");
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
                 "         [--instruments=1..4] [--seconds=N] [--state] [--cc-map] [--pcm=NAME]\n"
                 "         [--output-protection=on|off (default on)]\n"
                 "         [--listen=PORT (local HTTP; GRAFITED_TOKEN required)]\n"
                 "grafited --list-midi [--backend=BACKEND]\n"
                 "grafited --self-test | --self-test-multigraph\n"
                 "Foreground service; Ctrl-C/SIGTERM stops it. HTTP is opt-in and loopback-only.\n";
}

// A resource owns its control adapters, not its compiled graph. Graph
// storage is owned by the shared RuntimeHost. All bindings are setup-only.
class InstrumentRuntime {
public:
    InstrumentRuntime(unsigned id, const Options& o)
        : id_(id), voices_(o.voices), channel_(o.channel),
          virtual_midi_(!o.demo && (!o.midi || id != 1)),
          parameter_control_(!o.demo)
    {}

    void bind(BuiltRuntime& built, dsp::PolyphonicVoiceNode& poly,
              const std::string& name)
    {
        poly_ = &poly;
        output_ = built.bindings.audio_output({name, "Stereo"});
        if (output_.graph.value != id_)
            throw std::logic_error("Unexpected instrument graph identity");
        midi_ = built.event_queues.at(name + "/midi");
        parameters_ = built.event_queues.at(name + "/parameters");
        auto& host = *built.host;
        timed = std::make_unique<TimedMidiInput>(host.clock(), *midi_, block * 3);
        const auto schema = poly_->parameter_descriptors(dsp::PolyphonicVoiceNode::parameter_input);
        schema_.assign(schema.begin(), schema.end());
        input_ = std::make_unique<ParameterInput>(
            schema_, host.clock(), *parameters_, block * 3);
    }

    unsigned id() const noexcept { return id_; }
    unsigned voices() const noexcept { return voices_; }
    unsigned channel() const noexcept { return channel_; }
    bool virtual_midi() const noexcept { return virtual_midi_; }
    bool parameter_control() const noexcept { return parameter_control_; }
    DomainAudioOutputAddress output_address() const noexcept
    {
        return output_;
    }

    // Setup-only absolute scheduling used by deterministic tests/demo.
    void schedule_note(FrameIndex frame, unsigned note, unsigned velocity)
    {
        if (midi_->submit(frame, event::MidiEvent::make(0,
                (velocity ? 0x90 : 0x80) | (channel_ - 1), note, velocity)) !=
            event::SubmitResult::accepted)
            throw std::runtime_error("Cannot queue scheduled note");
    }

    void schedule_parameter(FrameIndex frame, ParameterId id, double target)
    {
        if (input_->submit_frame(frame, id, target) != ParameterSubmitResult::accepted)
            throw std::runtime_error("Cannot queue scheduled parameter");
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

    const std::vector<ParameterDescriptor>& schema() const noexcept { return schema_; }
    ParameterSubmitResult set_parameter(ParameterId id, double target,
                                        FrameIndex& adjustment)
    {
        return input_->submit_arrival(monotonic_now(), id, target, adjustment);
    }
    MidiSubmitResult send_midi(std::uint8_t status, std::uint8_t a,
                               std::uint8_t b, FrameIndex& adjustment)
    {
        const std::array<std::uint8_t, 3> bytes{status, a, b};
        return timed->submit_arrival(monotonic_now(), bytes, adjustment);
    }

    const dsp::PolyphonicState& state() { return *poly_->read_state(); }
    void report_state() { report_live_state(*poly_); }
    auto midi_stats() const { return midi_->stats(); }
    auto parameter_stats() const { return parameters_->stats(); }

    std::unique_ptr<TimedMidiInput> timed;

private:
    unsigned id_, voices_, channel_;
    bool virtual_midi_, parameter_control_;
    DomainAudioOutputAddress output_{};
    dsp::PolyphonicVoiceNode* poly_ = nullptr;
    event::ScheduledEventQueue* midi_ = nullptr;
    event::ScheduledEventQueue* parameters_ = nullptr;
    std::vector<ParameterDescriptor> schema_;
    std::unique_ptr<ParameterInput> input_;
};

// Fixed instrument registry and prepared execution domain. Each instrument
// has separate MIDI/control inputs and snapshot. For N>1 a final graph
// receives the domain's deterministic fan-in and applies 1/N static gain.
class SynthRuntime {
public:
    explicit SynthRuntime(const Options& o)
    {
        if (!o.instruments || o.instruments > 4)
            throw std::invalid_argument("Invalid instrument count");
        ModuleRegistry registry;
        dsp::register_builtin_modules(registry);
        // Application-local factory: the resource key links the typed
        // snapshot consumer to the exact instance created by the builder.
        // The registry and this non-owning table exist only during setup.
        std::map<std::string, dsp::PolyphonicVoiceNode*> instances;
        registry.register_module({"grafited.subtractive_synth",
            "Subtractive synthesizer", {
                {"resource", std::string{}, {}},
                {"voices", std::int64_t{8}, {}},
                {"channel", std::int64_t{0}, {}},
                {"gain", 0.1, {}},
                {"reserve", std::int64_t{2}, {}},
                {"cc_map", std::int64_t{0}, {}}}},
            [&instances](const ModuleConfig& c) {
                const auto& name = std::get<std::string>(c.at("resource"));
                const auto voices = std::get<std::int64_t>(c.at("voices"));
                const auto channel = std::get<std::int64_t>(c.at("channel"));
                const auto reserve = std::get<std::int64_t>(c.at("reserve"));
                const auto cc = std::get<std::int64_t>(c.at("cc_map"));
                const auto gain = std::get<double>(c.at("gain"));
                if (name.empty() || instances.count(name) ||
                    voices < 1 || voices > 128 || channel < 0 ||
                    channel > 15 || reserve < 0 || reserve > 32 ||
                    cc < 0 || cc > 1) {
                    throw std::invalid_argument("Invalid synth factory configuration");
                }
                auto poly = make_polyphonic_voice(
                    static_cast<std::size_t>(voices),
                    static_cast<unsigned>(channel), gain, {},
                    dsp::Waveform::saw,
                    dsp::SvfSpec{dsp::FilterMode::lowpass, 1000, 0.707},
                    Modulation::all, 2, 0.005, dsp::VoiceMix::root_capacity,
                    0.003, dsp::VoiceOverlapSpec{
                        static_cast<std::size_t>(reserve), 0.010});
                if (cc) bind_example_cc(*poly, gain);
                poly->enable_state_publication();
                instances.emplace(name, poly.get());
                return poly;
            });

        RuntimeDefinition definition;
        const auto name_for = [](unsigned id) {
            return "instrument_" + std::to_string(id);
        };
        for (unsigned id = 1; id <= o.instruments; ++id) {
            const auto name = name_for(id);
            GraphDefinition graph;
            graph.nodes = {{"voice", "grafited.subtractive_synth", {
                {"resource", name}, {"voices", std::int64_t{o.voices}},
                {"channel", std::int64_t{o.channel - 1}},
                {"gain", o.gain}, {"reserve", std::int64_t{o.reserve}},
                {"cc_map", std::int64_t{o.cc_map ? 1 : 0}}}}};
            graph.event_inputs = {"MIDI", "Parameters"};
            graph.audio_outputs = {{"Stereo", 2}};
            graph.event_input_connections = {
                {"MIDI", {"voice", dsp::PolyphonicVoiceNode::midi_input}},
                {"Parameters", {"voice", dsp::PolyphonicVoiceNode::parameter_input}}
            };
            graph.audio_output_connections = {{{"voice", {0}}, "Stereo"}};
            graph.parameter_buses = {
                {"Parameters", {"voice", dsp::PolyphonicVoiceNode::parameter_input}}
            };
            definition.domain.graphs.push_back({name, std::move(graph)});
            definition.event_inputs.push_back({name + "/midi", {name, "MIDI"}, 4096});
            definition.event_inputs.push_back(
                {name + "/parameters", {name, "Parameters"}, 256});
            instruments_.push_back(std::make_unique<InstrumentRuntime>(id, o));
        }
        if (o.instruments > 1) {
            GraphDefinition mixer;
            mixer.nodes = {{"gain", "grafite.gain", {
                {"channels", std::int64_t{2}},
                {"initial_gain", 1.0 / o.instruments}}}};
            mixer.audio_inputs = {{"Sum", 2}};
            mixer.audio_outputs = {{"Stereo", 2}};
            mixer.audio_input_connections = {{"Sum", {"gain", {0}}}};
            mixer.audio_output_connections = {{{"gain", {0}}, "Stereo"}};
            definition.domain.graphs.push_back({"mixer", std::move(mixer)});
            for (unsigned id = 1; id <= o.instruments; ++id) {
                definition.domain.audio_connections.push_back(
                    {{name_for(id), "Stereo"}, {"mixer", "Sum"}});
            }
            definition.audio_outputs = {{"mixer", "Stereo"}};
        } else {
            definition.audio_outputs = {{name_for(1), "Stereo"}};
        }
        auto built = RuntimeBuilder(registry).build(definition, {rate, block, 256});
        for (auto& instrument : instruments_) {
            const auto name = name_for(instrument->id());
            instrument->bind(built, *instances.at(name), name);
        }
        host = std::move(built.host);
    }

    std::size_t count() const noexcept { return instruments_.size(); }
    InstrumentRuntime& instrument(unsigned id)
    {
        if (!id || id > count()) throw std::invalid_argument("Unknown instrument");
        return *instruments_[id - 1];
    }
    void report_state()
    {
        for (const auto& instrument : instruments_) {
            if (count() > 1) std::cout << "instrument=" << instrument->id() << ' ';
            instrument->report_state();
        }
    }

    event::EventDrainStats midi_stats() const { return aggregate(true); }
    event::EventDrainStats parameter_stats() const { return aggregate(false); }

    // Declared first so instrument adapters are destroyed before host.
    std::unique_ptr<RuntimeHost> host;

private:
    event::EventDrainStats aggregate(bool midi) const
    {
        event::EventDrainStats result{};
        for (const auto& instrument : instruments_) {
            const auto stats = midi ? instrument->midi_stats() : instrument->parameter_stats();
            result.delivered += stats.delivered;
            result.late += stats.late;
            result.dropped += stats.dropped;
        }
        return result;
    }

    std::vector<std::unique_ptr<InstrumentRuntime>> instruments_;
};

int self_test()
{
    Options o;
    SynthRuntime synth(o);
    auto& instrument = synth.instrument(1);
    instrument.schedule_demo(o.channel, o.gain);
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
    const auto& state = instrument.state();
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

// Check actual sample routing, not just resource metadata. Compare the
// mixed native output against the two graph-owned diagnostic views while
// the synchronous test driver is the sole processing owner.
int self_test_multigraph()
{
    Options o;
    o.instruments = 2;
    SynthRuntime synth(o);
    auto& a = synth.instrument(1);
    auto& b = synth.instrument(2);
    a.schedule_note(0, 60, 100);
    a.schedule_note(12000, 60, 0);
    b.schedule_note(6000, 67, 100);
    b.schedule_note(18000, 67, 0);
    a.schedule_parameter(100, filter_cutoff_id, 2000);
    b.schedule_parameter(100, filter_cutoff_id, 500);
    const auto av = synth.host->diagnostic_audio(a.output_address());
    const auto bv = synth.host->diagnostic_audio(b.output_address());
    Meter meter(synth.host->processor());
    RuntimeSession<NullDriver> session(*synth.host,
        std::make_unique<NullDriver>(meter, 2, block, rate, false));
    session.start();
    constexpr FrameIndex frames = 48000;
    bool first_only = false, both = false, second_only = false;
    for (FrameIndex pos = 0; pos < frames;) {
        const auto n = static_cast<FrameCount>(std::min<FrameIndex>(block, frames - pos));
        session.driver().render(n);
        const auto out = session.driver().output();
        for (ChannelCount ch = 0; ch < out.channels(); ++ch)
            for (FrameCount i = 0; i < n; ++i) {
                const auto x = av(ch, i), y = bv(ch, i);
                if (std::abs(out(ch, i) - (x + y) * 0.5F) > 1e-7F)
                    throw std::runtime_error("Invalid multigraph mixer sample");
                first_only = first_only || (x != 0 && y == 0 && pos + i < 6000);
                both = both || (x != 0 && y != 0 && pos + i < 12000);
                second_only = second_only || (x == 0 && y != 0 && pos + i >= 12000);
            }
        pos += n;
    }
    session.stop();
    const auto check = [&](InstrumentRuntime& resource, double cutoff) {
        const auto& state = resource.state();
        const auto m = resource.midi_stats(), p = resource.parameter_stats();
        return state.frame_end == frames &&
            std::all_of(state.voices.begin(), state.voices.end(),
                        [](const auto& v) { return v.phase == dsp::VoicePhase::idle; }) &&
            std::any_of(state.parameters.begin(), state.parameters.end(),
                        [&](const auto& x) { return x.id == filter_cutoff_id && x.target == cutoff; }) &&
            !state.active_tails && !state.pending_transitions &&
            m.delivered == 2 && p.delivered == 1 && !m.late && !m.dropped &&
            !p.late && !p.dropped;
    };
    if (synth.host->graph_count() != 3 ||
        synth.host->stopped_frame_position() != frames ||
        !first_only || !both || !second_only || !check(a, 2000) ||
        !check(b, 500) || meter.nonfinite || !meter.sum)
        throw std::runtime_error("grafited multigraph self-test failed");
    std::cout << "grafited multigraph self-test PASS instruments=2 graphs=3 frames="
              << frames << " midi_delivered=4 parameter_delivered=2 peak="
              << meter.peak << " mixer_verified=1 final_idle=1\n";
    return 0;
}

#ifdef GRAFITED_LOCAL_HTTP
using daemon::HttpResponse;
using daemon::http_error;
using daemon::LocalHttp;

std::ostringstream json_stream()
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17) << std::boolalpha;
    return out;
}

void json_string(std::ostream& out, std::string_view value)
{
    out << '"';
    constexpr char hex[] = "0123456789abcdef";
    for (unsigned char c : value) {
        if (c == '"' || c == '\\') out << '\\' << static_cast<char>(c);
        else if (c < 32) out << "\\u00" << hex[c >> 4] << hex[c & 15];
        else out << static_cast<char>(c);
    }
    out << '"';
}

HttpResponse queued(FrameIndex adjustment)
{
    return {202, "{\"queued\":true,\"adjustment_frames\":" +
                 std::to_string(adjustment) + "}"};
}

HttpResponse result(ParameterSubmitResult r, FrameIndex adjustment)
{
    switch (r) {
    case ParameterSubmitResult::accepted: return queued(adjustment);
    case ParameterSubmitResult::unknown_id: return http_error(404, "unknown_parameter");
    case ParameterSubmitResult::out_of_range: return http_error(422, "parameter_out_of_range");
    case ParameterSubmitResult::full: return http_error(429, "queue_full");
    case ParameterSubmitResult::out_of_order: return http_error(409, "out_of_order");
    default: return http_error(503, "clock_unavailable_or_out_of_range");
    }
}

HttpResponse result(MidiSubmitResult r, FrameIndex adjustment)
{
    switch (r) {
    case MidiSubmitResult::accepted: return queued(adjustment);
    case MidiSubmitResult::invalid_message: return http_error(422, "invalid_midi");
    case MidiSubmitResult::full: return http_error(429, "queue_full");
    case MidiSubmitResult::out_of_order: return http_error(409, "out_of_order");
    default: return http_error(503, "clock_unavailable_or_out_of_range");
    }
}

double real_number(std::string_view value)
{
    std::istringstream in{std::string(value)};
    in.imbue(std::locale::classic());
    double x = 0;
    in >> std::noskipws >> x;
    if (!in || !in.eof() || !std::isfinite(x))
        throw std::invalid_argument("Invalid number");
    return x;
}

// All access to SynthRuntime, including reading the single-consumer
// snapshot and submitting to the application queues, is serialized here
// on the service owner. No socket thread or mutable DSP inspection.
HttpResponse control_request(const Options& o, SynthRuntime& synth,
                             std::string_view method, std::string_view target,
                             bool& shutdown)
{
    constexpr std::string_view prefix = "/v1/instruments/";
    if (shutdown) return http_error(503, "shutting_down");
    if (method == "GET") {
        if (target == "/") return {200, daemon::web::html, "text/html; charset=utf-8"};
        if (target == "/synth.css") return {200, daemon::web::css, "text/css; charset=utf-8"};
        if (target == "/synth.js") return {200, daemon::web::js, "text/javascript; charset=utf-8"};
        if (target == "/favicon.ico") return http_error(404, "no_favicon");
    }
    if (method == "GET") {
        auto out = json_stream();
        if (target == "/v1/status") {
            out << "{\"api_version\":1,\"running\":true,\"backend\":";
            json_string(out, o.backend);
            out << ",\"rate\":" << rate << ",\"max_block\":" << block
                << ",\"channel\":" << o.channel << ",\"virtual_midi\":"
                << synth.instrument(1).virtual_midi() << ",\"parameter_control\":"
                << synth.instrument(1).parameter_control()
                << ",\"instrument_count\":" << synth.count()
                << ",\"graph_count\":" << synth.host->graph_count() << '}';
            return {200, out.str()};
        }
        if (target == "/v1/instruments") {
            out << "{\"instruments\":[";
            for (unsigned id = 1; id <= synth.count(); ++id) {
                if (id > 1) out << ',';
                const auto& resource = synth.instrument(id);
                out << "{\"id\":" << id << ",\"graph_id\":" << id
                    << ",\"kind\":\"subtractive_synth\",\"name\":";
                json_string(out, synth.count() == 1 ? "GRAFITE Synth" :
                            "GRAFITE Synth " + std::to_string(id));
                out << ",\"voices\":" << resource.voices()
                    << ",\"channel\":" << resource.channel()
                    << ",\"virtual_midi\":" << resource.virtual_midi()
                    << ",\"parameter_control\":" << resource.parameter_control() << '}';
            }
            out << "]}";
            return {200, out.str()};
        }
    }
    if (method == "POST" && target == "/v1/shutdown") {
        shutdown = true;
        return {202, "{\"stopping\":true}"};
    }
    if (!target.starts_with(prefix)) return http_error(404, "unknown_endpoint");
    target.remove_prefix(prefix.size());
    const auto slash = target.find('/');
    if (slash == target.npos) return http_error(404, "unknown_endpoint");
    unsigned id = 0;
    try {
        id = number(std::string(target.substr(0, slash)), 1, 0xffffffffu);
    } catch (const std::invalid_argument&) {
        return http_error(404, "unknown_instrument");
    }
    if (id > synth.count()) return http_error(404, "unknown_instrument");
    auto& instrument = synth.instrument(id);
    target.remove_prefix(slash);
    if (method == "GET") {
        auto out = json_stream();
        if (target == "/parameters") {
            out << "{\"parameters\":[";
            bool first = true;
            for (const auto& d : instrument.schema()) {
                if (!first) out << ',';
                first = false;
                out << "{\"id\":" << d.id.value << ",\"key\":";
                json_string(out, d.key);
                out << ",\"label\":";
                json_string(out, d.label);
                out << ",\"unit\":";
                json_string(out, d.unit);
                out << ",\"minimum\":" << d.minimum
                    << ",\"maximum\":" << d.maximum
                    << ",\"default\":" << d.default_value << '}';
            }
            out << "]}";
        } else if (target == "/state") {
            const auto& s = instrument.state();
            out << "{\"sequence\":" << s.sequence << ",\"frame_end\":" << s.frame_end
                << ",\"reset\":" << s.reset << ",\"sustain\":" << s.sustain
                << ",\"wheel\":" << s.wheel << ",\"bend\":" << s.bend
                << ",\"master_effective\":" << s.master_gain_effective
                << ",\"mapped_cc\":" << s.mapped_cc
                << ",\"active_tails\":" << s.active_tails
                << ",\"pending_transitions\":" << s.pending_transitions
                << ",\"stolen_debt\":" << s.stolen_debt << ",\"parameters\":[";
            bool first = true;
            for (const auto& p : s.parameters) {
                if (!first) out << ',';
                first = false;
                out << "{\"id\":" << p.id.value << ",\"target\":" << p.target << '}';
            }
            out << "],\"voices\":[";
            first = true;
            for (const auto& v : s.voices) {
                if (!first) out << ',';
                first = false;
                out << "{\"phase\":\"" << (v.phase == dsp::VoicePhase::idle ? "idle" :
                    v.phase == dsp::VoicePhase::releasing ? "releasing" : "active")
                    << "\",\"note\":" << unsigned(v.note)
                    << ",\"velocity\":" << unsigned(v.velocity)
                    << ",\"pressed\":" << v.pressed << ",\"graph_id\":" << v.graph_id
                    << ",\"blend_remaining\":" << v.blend_remaining
                    << ",\"attack_remaining\":" << v.attack_remaining << '}';
            }
            out << "]}";
        } else return http_error(404, "unknown_endpoint");
        return {200, out.str()};
    }
    try {
        constexpr std::string_view param = "/parameters/";
        constexpr std::string_view note = "/notes/";
        if (target.starts_with(param)) {
            if (!instrument.parameter_control()) return http_error(409, "demo_owns_control");
            target.remove_prefix(param.size());
            const auto pos = target.find("?value=");
            if (pos == target.npos) return http_error(400, "missing_value");
            const auto id = number(std::string(target.substr(0, pos)), 1, 0xffffffffu);
            const auto x = real_number(target.substr(pos + 7));
            FrameIndex adjustment = 0;
            const auto r = instrument.set_parameter({id}, x, adjustment);
            return result(r, adjustment);
        }
        if (target.starts_with(note) || target == "/panic") {
            if (!instrument.virtual_midi()) return http_error(409, "midi_source_occupied");
            FrameIndex adjustment = 0;
            if (target == "/panic") {
                const auto r = instrument.send_midi(0xb0 | (instrument.channel() - 1), 120, 0, adjustment);
                return result(r, adjustment);
            }
            target.remove_prefix(note.size());
            const auto pos = target.find("?velocity=");
            if (pos == target.npos) return http_error(400, "missing_velocity");
            const auto n = number(std::string(target.substr(0, pos)), 0, 127);
            const auto v = number(std::string(target.substr(pos + 10)), 0, 127);
            const auto r = instrument.send_midi((v ? 0x90 : 0x80) | (instrument.channel() - 1),
                                           n, v, adjustment);
            return result(r, adjustment);
        }
    } catch (const std::invalid_argument&) {
        return http_error(400, "invalid_argument");
    }
    return http_error(404, "unknown_endpoint");
}
#endif

struct NoMidi { void stop() noexcept {} };

template <typename Driver, typename OpenMidi, typename Finished, typename Report>
int run_live(const Options& o, SynthRuntime& synth, Meter& meter,
             OutputProtectionProcessor& protection,
             std::unique_ptr<Driver> driver, OpenMidi open_midi,
             Finished finished, Report report
#ifdef GRAFITED_LOCAL_HTTP
             , LocalHttp* http
#endif
             )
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
#ifdef GRAFITED_LOCAL_HTTP
    bool shutdown = false;
#endif
    std::cout << "grafited ready backend=" << o.backend << " voices=" << o.voices
              << " instruments=" << synth.count() << " graphs=" << synth.host->graph_count()
              << " rate=" << rate << " block=" << block
              << " output_protection=" << (o.protect_output ? "on" : "off")
              << " midi=" << (o.midi ? "physical" : o.demo ? "demo" : o.listen ? "virtual" : "none")
              << std::endl;
#ifdef GRAFITED_LOCAL_HTTP
    if (http) std::cout << "grafited http=127.0.0.1:" << http->port() << std::endl;
#endif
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
#ifdef GRAFITED_LOCAL_HTTP
        if (http) {
            http->poll([&](auto method, auto target) {
                return control_request(o, synth, method, target, shutdown);
            });
            if (shutdown && !http->busy()) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(http ? 2 : 20));
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
#endif
    }
    if (midi) midi->stop();
    session.stop();
    const auto safety = protection.stats();
    healthy = report(session.driver(), midi.get()) && healthy &&
              !safety.invalid_blocks && !meter.nonfinite;
    const auto m = synth.midi_stats();
    const auto p = synth.parameter_stats();
    std::cout << "grafited stopped frames=" << synth.host->stopped_frame_position()
              << " midi_delivered=" << m.delivered << " midi_late=" << m.late
              << " midi_dropped=" << m.dropped << " parameter_delivered=" << p.delivered
              << " parameter_late=" << p.late << " parameter_dropped=" << p.dropped
              << " nonfinite=" << meter.nonfinite << " peak=" << meter.peak
              << " output_clipped=" << safety.clipped
              << " output_nonfinite_replaced=" << safety.nonfinite
              << " output_invalid_blocks=" << safety.invalid_blocks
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
#ifdef GRAFITED_LOCAL_HTTP
    std::optional<LocalHttp> http;
    if (o.listen) {
        const char* token = std::getenv("GRAFITED_TOKEN");
        if (!token || !daemon::valid_token(token))
            throw std::invalid_argument("GRAFITED_TOKEN must have 32..128 URL-safe characters");
        http.emplace(*o.listen, token);
    }
    auto* listener = http ? &*http : nullptr;
#endif
    SynthRuntime synth(o);
    if (o.demo) synth.instrument(1).schedule_demo(o.channel, o.gain);
    Meter meter(synth.host->processor());
    OutputProtectionProcessor protection(meter, o.protect_output);
    if (o.backend == "null") {
        return run_live(o, synth, meter, protection,
            std::make_unique<NullDriver>(protection, 2, block, rate),
            [] { return std::unique_ptr<NoMidi>{}; },
            [](const auto&) { return false; },
            [](const auto&, const auto*) { return true; }
#ifdef GRAFITED_LOCAL_HTTP
            , listener
#endif
            );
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
            const auto& source = available[*o.midi];
            auto input = std::make_unique<Midi>(source.endpoint, *synth.instrument(1).timed);
            std::cout << "midi_source_index=" << *o.midi
                      << " midi_source_name=" << std::quoted(source.name)
                      << " coremidi_endpoint=" << source.endpoint << std::endl;
            return input;
        };
        const auto report = [](const CoreAudioOutputBackend& d, const Midi* m) {
            const auto a = d.diagnostics();
            if (m) {
                const auto s = m->stats();
                std::cout << "midi_callbacks=" << s.callbacks
                          << " midi_busy_callbacks=" << s.busy_callbacks
                          << " midi_busy_packets=" << s.busy_packets
                          << " midi_closed_callbacks=" << s.closed_callbacks
                          << " midi_closed_packets=" << s.closed_packets
                          << " midi_packets=" << s.packets.packets
                          << " midi_bytes=" << s.packets.bytes
                          << " midi_fallback_packets=" << s.packets.fallback_packets
                          << " midi_messages=" << s.packets.messages
                          << " midi_accepted=" << s.packets.accepted
                          << " midi_invalid=" << s.packets.invalid_message
                          << " midi_clock_unavailable=" << s.packets.clock_unavailable
                          << " midi_time_range=" << s.packets.timestamp_out_of_range
                          << " midi_full=" << s.packets.full
                          << " midi_out_of_order=" << s.packets.out_of_order
                          << " midi_timing_adjustments=" << s.packets.timing_adjustments
                          << " midi_max_adjustment_frames=" << s.packets.max_adjustment_frames
                          << " midi_native_timestamp_regressions=" << s.packets.native_timestamp_regressions
                          << " midi_malformed=" << s.packets.malformed
                          << " midi_skipped_sysex_bytes=" << s.packets.skipped_sysex_bytes
                          << " midi_orphan_data_bytes=" << s.packets.orphan_data_bytes
                          << " midi_cleanup_errors=" << s.cleanup_errors << '\n';
                if (!s.callbacks)
                    std::cerr << "No CoreMIDI callbacks observed; check the selected source if MIDI was expected.\n";
                else if (!s.packets.accepted)
                    std::cerr << "No MIDI messages accepted; inspect input counters.\n";
                if (s.cleanup_errors || s.busy_callbacks || s.packets.full ||
                    s.packets.out_of_order || s.packets.invalid_message ||
                    s.packets.clock_unavailable || s.packets.timestamp_out_of_range)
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
        return run_live(o, synth, meter, protection,
            std::make_unique<CoreAudioOutputBackend>(protection, rate, block),
            open_midi, [](const auto&) { return false; }, report
#ifdef GRAFITED_LOCAL_HTTP
            , listener
#endif
            );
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
            const auto& source = available[*o.midi];
            auto input = std::make_unique<Midi>(source.address, *synth.instrument(1).timed);
            std::cout << "midi_source_index=" << *o.midi
                      << " midi_source_name=" << std::quoted(source.name)
                      << " alsa_address=" << source.address.client
                      << ':' << source.address.port << std::endl;
            return input;
        };
        return run_live(o, synth, meter, protection,
            std::make_unique<io::alsa::AlsaPlayback>(config, protection, block, std::nullopt),
            open_midi, [](const auto& d) { return d.transfer_finished(); },
            [](const auto& d, const Midi* m) {
                const auto a = d.diagnostics();
                std::cout << "alsa_xruns=" << a.xruns << " alsa_error=" << a.error
                          << " alsa_cleanup_error=" << a.cleanup_error << '\n';
                if (m) {
                    const auto s = m->stats();
                    std::cout << "midi_received=" << s.received
                              << " midi_unsupported=" << s.unsupported
                              << " midi_invalid=" << s.invalid
                              << " midi_foreign=" << s.foreign
                              << " midi_arrival_timestamps=" << s.arrival_timestamps
                              << " midi_accepted=" << s.accepted
                              << " midi_clock_unavailable=" << s.clock_unavailable
                              << " midi_time_range=" << s.time_range
                              << " midi_full=" << s.full
                              << " midi_out_of_order=" << s.out_of_order
                              << " midi_overruns=" << s.overruns
                              << " midi_timing_adjustments=" << s.timing_adjustments
                              << " midi_max_adjustment_frames=" << s.max_adjustment_frames
                              << " midi_last_rejected_status=" << s.last_rejected_status
                              << " midi_last_rejected_data1=" << s.last_rejected_data1
                              << " midi_last_rejected_data2=" << s.last_rejected_data2
                              << " midi_cleanup_errors=" << s.cleanup_errors
                              << " midi_error=" << s.error << '\n';
                    if (!s.received)
                        std::cerr << "No ALSA MIDI events observed; check the selected source if MIDI was expected.\n";
                    else if (!s.accepted)
                        std::cerr << "No MIDI messages accepted; inspect input counters.\n";
                    if (s.error || s.cleanup_errors || s.full || s.out_of_order ||
                        s.overruns || s.invalid || s.clock_unavailable || s.time_range)
                        return false;
                }
                return !a.error && !a.cleanup_error;
            }
#ifdef GRAFITED_LOCAL_HTTP
            , listener
#endif
            );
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
    if (argc == 2 && std::string(argv[1]) == "--self-test-multigraph") return self_test_multigraph();
    const auto options = parse(argc, argv);
    if (options.list_midi) { list_midi(options); return 0; }
    return launch(options);
} catch (const std::exception& e) {
    std::cerr << "grafited: " << e.what() << '\n';
    return 1;
}
