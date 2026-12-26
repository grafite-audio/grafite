// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../support/signal_metrics.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <iostream>
#include <memory>
#include <numbers>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "grafite/dsp/oversampled_ladder.hpp"
#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/session_file.hpp"

namespace sess = grafite::session;
using namespace grafite;

namespace {

constexpr FrameCount block = 512;
constexpr FrameCount total = 49152;
constexpr double rate = 48000;
constexpr FrameCount first_note = 32;
constexpr FrameCount tune_update = 12000;
constexpr FrameCount ramp = 960;
constexpr FrameCount overlap = 16000;
constexpr FrameCount lower_note = 17000;
constexpr FrameCount lower_up = 18000;
constexpr FrameCount return_note = 20000;
constexpr FrameCount bend = 20500;
constexpr FrameCount center = 21000;
constexpr FrameCount pedal_on = 22000;
constexpr FrameCount key_up = 24000;
constexpr FrameCount pedal_off = 25000;
constexpr FrameCount second_attack = 35000;
constexpr FrameCount kill = 40000;
constexpr FrameCount release_frames = 8640;

enum class Mode { held, performance, response, stress };

struct Setup {
    Mode mode = Mode::held;
    unsigned note = 69;
    double cutoff = 600;
    double q = 0.8; // Historical SVF fixture only.
    double resonance = 1;
    double drive = 1;
    double response_level = 1;
    bool svf_reference = false;
    double master = 0.08;
    bool retune = false;
    bool pitch_shift = false;
    bool glide = false;
    unsigned retrigger = 0;
    bool source_switches = false;
    bool all_sources = false;
    bool fixed3 = false;
    bool low3 = false;
    bool frequency_changes = false;
    bool sine3 = false;
    bool modulation = false;
    bool filter_modulation = false;
    double tracking_depth = 0;
    bool release_switches = false;
    double release_mode = 0;
    double contour_depth = 2500;
};

struct Driver {
    explicit Driver(io::AudioProcessor& inner) : inner(inner) {}
    void start() {}
    void stop() {}
    io::AudioProcessor& inner;
    AudioBuffer audio{1, block}, input{1, block};
    void render()
    {
        const std::array<ConstAudioBufferView, 1> in{input.view()};
        std::array<AudioBufferView, 1> out{audio.view()};
        inner.process(in, out, block);
    }
};

void config(sess::SessionDefinition& d, const std::string& module,
            const std::string& key, ModuleConfig::mapped_type value)
{
    auto& modules = d.graphs.at(0).modules;
    const auto it = std::find_if(modules.begin(), modules.end(),
        [&](const auto& m) { return m.identity.id == module; });
    GRAFITE_CHECK(it != modules.end());
    it->config[key] = std::move(value);
}

// Observe one existing output port, without changing internal links or
// adding production instrumentation. Every render owns a fresh runtime.
std::vector<Sample> render(const std::string& module, const std::string& port,
                           Setup setup = {},
                           double* processing_ns_per_sample = nullptr)
{
    sess::ModuleCatalog catalog;
    sess::register_builtin_provider(catalog);
    auto d = sess::load_session(
        "examples/instruments/subtractive/subtractive.session.json",
        catalog.registry());
    if (setup.svf_reference) {
        // Explicit historical reference, not the shipped instrument.
        for (auto& m : d.graphs.at(0).modules) {
            if (m.identity.id != "filter") continue;
            m.type = "grafite.modulated_svf";
            m.config.erase("factor");
            m.config.erase("resonance");
            m.config.erase("drive");
            m.config["mode"] = std::string("lowpass");
            m.config["q"] = 0.8;
        }
    }
    auto& links = d.graphs.at(0).audio_output_connections;
    auto main = std::find_if(links.begin(), links.end(), [](const auto& link) {
        return link.destination == "mono";
    });
    GRAFITE_CHECK(main != links.end());
    main->source = {module, port};

    if (setup.mode == Mode::response || setup.mode == Mode::stress) {
        config(d, "contour", "initial", 0.0);
        config(d, "filter", "cutoff", setup.cutoff);
        if (setup.svf_reference) config(d, "filter", "q", setup.q);
        else {
            config(d, "filter", "resonance", setup.resonance);
            config(d, "filter", "drive", setup.drive);
        }
        config(d, "master", "initial_gain", setup.master);
        for (unsigned i = 1; i <= 3; ++i) {
            const auto suffix = std::to_string(i);
            config(d, "osc" + suffix, "waveform", std::string("sine"));
            config(d, "tune" + suffix, "initial_gain", 1.0);
            config(d, "level" + suffix, "initial_gain",
                   setup.mode == Mode::stress ? 4.0 : (i == 1 ? setup.response_level : 0.0));
        }
    }

    if (setup.all_sources) {
        for (unsigned i = 1; i <= 3; ++i)
            config(d, "level" + std::to_string(i), "initial_gain", 1.0);
        config(d, "noise_level", "initial_gain", 1.0);
        config(d, "enable_noise", "enabled", 1.0);
    }
    config(d, "osc3_frequency", "mode", setup.fixed3 ? 1.0 : 0.0);
    config(d, "osc3_frequency", "range", setup.low3 ? 1.0 : 0.0);
    if (setup.fixed3) config(d, "osc3_frequency", "frequency", 640.0);
    if (setup.sine3) config(d, "osc3", "waveform", std::string("sine"));
    if (setup.modulation) {
        config(d, "osc1", "waveform", std::string("sine"));
        config(d, "osc2", "waveform", std::string("sine"));
        config(d, "pitch_mod_depth1", "initial", 12.0);
        config(d, "pitch_mod_depth2", "initial", 7.0);
        config(d, "pitch_mod_enable1", "enabled", 1.0);
    }
    if (setup.filter_modulation) {
        config(d, "filter_mod_depth", "initial", 2.0);
        config(d, "filter_mod_enable", "enabled", 1.0);
    }
    config(d, "filter_tracking", "depth", setup.tracking_depth);
    config(d, "release_mode", "mode", setup.release_mode);
    if (setup.mode != Mode::response && setup.mode != Mode::stress)
        config(d, "contour", "initial", setup.contour_depth);
    const sess::SessionBuilder builder(catalog.registry(), catalog.contracts());
    auto built = builder.build(d);
    auto& queue = *built.runtime.event_queues.at("keyboard");
    // Compose independent test timelines before admission. This is
    // offline fixture setup, not part of the processing callback.
    struct ScheduledMidi {
        FrameCount frame;
        unsigned status, a, b;
    };
    std::vector<ScheduledMidi> timeline;
    const auto midi = [&](FrameCount frame, unsigned status, unsigned a,
                          unsigned b) {
        timeline.push_back({frame, status, a, b});
    };
    midi(first_note, 0x90, setup.note, 100);
    if (setup.modulation) {
        GRAFITE_CHECK(setup.mode == Mode::held);
        midi(4096, 0xb0, 1, 64);
        midi(8192, 0xb0, 1, 127);
        midi(20000, 0xb0, 1, 0);
        midi(24000, 0xb0, 1, 127);
        midi(40000, 0xb0, 121, 0);
    }
    if (setup.filter_modulation && !setup.modulation) {
        midi(4096, 0xb0, 1, 127);
        midi(30000, 0xb0, 1, 0);
    }
    if (setup.mode == Mode::performance) {
        midi(overlap, 0x90, 81, 100);
        midi(lower_note, 0x90, 57, 100);
        midi(lower_up, 0x80, 57, 0);
        midi(return_note, 0x80, 81, 0);
        midi(bend, 0xe0, 127, 127);
        midi(center, 0xe0, 0, 64);
        midi(pedal_on, 0xb0, 64, 127);
        midi(key_up, 0x80, 69, 0);
        midi(pedal_off, 0xb0, 64, 0);
        midi(second_attack, 0x90, 69, 100);
        midi(kill, 0xb0, 120, 0);
    }
    // A strict producer queue rejects decreasing timestamps. Stable
    // sorting merges the timelines without moving any event or changing
    // the relative order of equal-frame events.
    std::stable_sort(timeline.begin(), timeline.end(),
        [](const auto& a, const auto& b) { return a.frame < b.frame; });
    for (const auto& m : timeline) {
        const auto result = queue.submit(m.frame, event::MidiEvent::make(
            0, static_cast<std::uint8_t>(m.status),
            static_cast<std::uint8_t>(m.a),
            static_cast<std::uint8_t>(m.b)));
        const auto message = "MIDI fixture admission at frame " +
            std::to_string(m.frame) + ", status " + std::to_string(m.status) +
            ", result " + std::to_string(static_cast<int>(result));
        GRAFITE_CHECK_MSG(result == event::SubmitResult::accepted,
                          message.c_str());
    }
    if (setup.release_switches) {
        const auto& desc = built.resolved.parameter({"voice", "release_mode", "mode"});
        auto& control = *built.runtime.event_queues.at("release_mode_control");
        // Apply both modes on the host timeline. The second event
        // occurs during release and must not retime either envelope.
        GRAFITE_CHECK(control.submit(pedal_off, event::ParameterEvent::make(0, desc.id, 2))
                      == event::SubmitResult::accepted);
        GRAFITE_CHECK(control.submit(pedal_off + 100, event::ParameterEvent::make(0, desc.id, 1))
                      == event::SubmitResult::accepted);
    }
    if (setup.retune) {
        const auto& p = built.resolved.parameter({"voice", "tune2", "gain"});
        GRAFITE_CHECK(built.runtime.event_queues.at("tune2_control")->submit(
            tune_update, event::ParameterEvent::make(0, p.id, 1.25))
            == event::SubmitResult::accepted);
    }

    if (setup.retrigger) {
        const auto& desc = built.resolved.parameter({"voice", "articulation", "retrigger"});
        GRAFITE_CHECK(built.runtime.event_queues.at("articulation_control")->submit(
            0, event::ParameterEvent::make(0, desc.id, setup.retrigger))
            == event::SubmitResult::accepted);
    }
    if (setup.glide) {
        const auto& desc = built.resolved.parameter({"voice", "articulation", "glide"});
        GRAFITE_CHECK(built.runtime.event_queues.at("articulation_control")->submit(
            0, event::ParameterEvent::make(0, desc.id, 0.02))
            == event::SubmitResult::accepted);
    }
    if (setup.pitch_shift) {
        const auto set = [&](const std::string& input, const std::string& key,
                             double value) {
            const auto& desc = built.resolved.parameter({"voice", input, key});
            GRAFITE_CHECK(built.runtime.event_queues.at(input + "_control")->submit(
                tune_update, event::ParameterEvent::make(0, desc.id, value))
                == event::SubmitResult::accepted);
        };
        set("master_pitch", "cents", 50);
        set("pitch2", "range", 4);
        set("pitch2", "cents", -50);
    }

    if (setup.source_switches) {
        const auto set = [&](const std::string& input, const std::string& key,
                             FrameCount frame, double value) {
            const auto& desc = built.resolved.parameter({"voice", input, key});
            GRAFITE_CHECK(built.runtime.event_queues.at(input + "_control")->submit(
                frame, event::ParameterEvent::make(0, desc.id, value))
                == event::SubmitResult::accepted);
        };
        set("enable3", "enabled", 12000, 0);
        set("level3", "gain", 14000, 0.5);
        set("enable3", "enabled", 18000, 1);
        set("enable_noise", "enabled", 12000, 1);
        set("enable_noise", "enabled", 18000, 0);
    }
    if (setup.frequency_changes) {
        const auto set = [&](const std::string& key, FrameCount frame, double value) {
            const auto& desc = built.resolved.parameter({"voice", "osc3_frequency", key});
            GRAFITE_CHECK(built.runtime.event_queues.at("osc3_frequency_control")->submit(
                frame, event::ParameterEvent::make(0, desc.id, value))
                == event::SubmitResult::accepted);
        };
        set("frequency", 10000, 640);
        set("mode", 12000, 1);
        set("range", 16000, 1);
        set("mode", 20000, 0);
        set("range", 24000, 0);
    }
    if (setup.modulation) {
        const auto set = [&](const std::string& input, const std::string& key,
                             FrameCount frame, double value) {
            const auto& desc = built.resolved.parameter({"voice", input, key});
            GRAFITE_CHECK(built.runtime.event_queues.at(input + "_control")->submit(
                frame, event::ParameterEvent::make(0, desc.id, value))
                == event::SubmitResult::accepted);
        };
        set("mod_mix", "mix", 12000, 0.25);
        set("mod_mix", "mix", 16000, 1);
        set("mod_mix", "mix", 26000, 0);
        set("pitch_mod_depth1", "depth", 10000, 6);
        set("pitch_mod_enable2", "enabled", 14000, 1);
        set("pitch_mod_enable1", "enabled", 30000, 0);
    }
    if (setup.filter_modulation) {
        const auto set = [&](const std::string& input, const std::string& key,
                             FrameCount frame, double value) {
            const auto& desc = built.resolved.parameter({"voice", input, key});
            GRAFITE_CHECK(built.runtime.event_queues.at(input + "_control")->submit(
                frame, event::ParameterEvent::make(0, desc.id, value))
                == event::SubmitResult::accepted);
        };
        set("filter_mod_depth", "depth", 10000, 1);
        set("filter_tracking", "depth", 14000, 1);
        set("filter_mod_enable", "enabled", 32000, 0);
    }
    auto& host = *built.runtime.host;
    runtime::RuntimeSession<Driver> run(
        host, std::make_unique<Driver>(host.processor()));
    std::vector<Sample> result;
    result.reserve(total);
    double elapsed_ns = 0;
    run.start();
    for (FrameCount n = 0; n < total; n += block) {
        if (processing_ns_per_sample) {
            const auto start = std::chrono::steady_clock::now();
            run.driver().render();
            elapsed_ns += std::chrono::duration<double, std::nano>(
                std::chrono::steady_clock::now() - start).count();
        } else {
            run.driver().render();
        }
        const auto audio = run.driver().audio.view();
        for (FrameCount i = 0; i < block; ++i)
            result.push_back(audio(0, i));
    }
    run.stop();
    if (processing_ns_per_sample)
        *processing_ns_per_sample = elapsed_ns / total;
    GRAFITE_CHECK(host.stopped_frame_position() == total);
    GRAFITE_CHECK(grafite::test::signal_metrics(result).nonfinite == 0);
    return result;
}

double frequency(std::span<const Sample> x)
{
    double first = 0, last = 0;
    unsigned count = 0;
    for (std::size_t n = 1; n < x.size(); ++n) {
        if (x[n - 1] <= 0 && x[n] > 0) {
            const double a = x[n - 1], b = x[n];
            const double crossing = static_cast<double>(n - 1) - a / (b - a);
            if (!count) first = crossing;
            last = crossing;
            ++count;
        }
    }
    GRAFITE_CHECK(count > 10 && last > first);
    return rate * (count - 1) / (last - first);
}

void check_tuning()
{
    const std::array<double, 3> expected{
        440.0, 440.0 * std::exp2(7.0 / 1200), 220.0};
    for (unsigned i = 0; i < expected.size(); ++i) {
        const auto suffix = std::to_string(i + 1);
        const auto pitch = render("tune" + suffix, "audio");
        const auto wave = render("osc" + suffix, "audio");
        GRAFITE_CHECK_NEAR(pitch[4096], expected[i], 1e-4);
        const double measured = frequency(
            std::span<const Sample>(wave).subspan(2048));
        GRAFITE_CHECK_NEAR(measured, expected[i], 0.03);
        std::cout << "osc" << suffix << "_fundamental_hz=" << measured << '\n';
    }

    Setup setup;
    setup.retune = true;
    const auto original = render("tune2", "audio");
    const auto changed = render("tune2", "audio", setup);
    const double r0 = std::exp2(7.0 / 1200);
    for (FrameCount n = 0; n < total; ++n) {
        const auto steps = n < tune_update ? 0 :
            std::min<FrameCount>(n - tune_update + 1, ramp);
        const double expected_hz = 440 * (r0 + (1.25 - r0) * steps / ramp);
        GRAFITE_CHECK_NEAR(changed[n], expected_hz, 1e-4);
        if (!steps) GRAFITE_CHECK(changed[n] == original[n]);
    }
    const auto retuned_wave = render("osc2", "audio", setup);
    GRAFITE_CHECK_NEAR(frequency(std::span<const Sample>(retuned_wave)
                                .subspan(tune_update + ramp)), 550, 0.03);
    for (const auto* id : {"tune1", "tune3", "osc1", "osc3"}) {
        const auto a = render(id, "audio");
        const auto b = render(id, "audio", setup);
        GRAFITE_CHECK(a == b);
    }
    Setup transposed;
    transposed.pitch_shift = true;
    for (unsigned i = 1; i <= 3; ++i) {
        const auto id = "pitch" + std::to_string(i);
        const auto before = render(id, "frequency");
        const auto after = render(id, "frequency", transposed);
        for (FrameCount n = 0; n < tune_update; ++n)
            GRAFITE_CHECK(before[n] == after[n]);
        const double multiplier = i == 2 ? 2 : std::exp2(50.0 / 1200);
        GRAFITE_CHECK_NEAR(after[tune_update + ramp], expected[i-1] * multiplier, 0.001);
    }
}

void check_independent_frequency()
{
    for (bool fixed : {false, true}) {
        for (bool low : {false, true}) {
            Setup setup;
            setup.fixed3 = fixed;
            setup.low3 = low;
            setup.sine3 = true;
            const double expected = (fixed ? 320.0 : 220.0) / (low ? 64 : 1);
            const auto hz = render("pitch3", "frequency", setup);
            GRAFITE_CHECK_NEAR(hz[4096], expected, 1e-5);
            const auto wave = render("osc3", "audio", setup);
            double phase = 0;
            for (FrameCount i = 0; i < total; ++i) {
                GRAFITE_CHECK_NEAR(wave[i],
                    std::sin(2 * std::numbers::pi_v<double> * phase), 1e-5);
                phase += hz[i] / rate;
                phase -= std::floor(phase);
            }
            if (fixed) {
                setup.mode = Mode::performance;
                setup.glide = true;
                setup.pitch_shift = true;
                GRAFITE_CHECK(hz == render("pitch3", "frequency", setup));
                GRAFITE_CHECK(wave == render("osc3", "audio", setup));
            }
            std::cout << "osc3_fixed=" << fixed << " low=" << low
                      << " hz=" << hz[4096] << '\n';
        }
    }

    Setup changed;
    changed.frequency_changes = true;
    changed.sine3 = true;
    const auto hz = render("pitch3", "frequency", changed);
    GRAFITE_CHECK(hz[11999] == 220);
    GRAFITE_CHECK_NEAR(hz[12000], 220 + 100.0 / 960, 1e-4);
    GRAFITE_CHECK(hz[12959] == 320);
    GRAFITE_CHECK(hz[16959] == 5);
    GRAFITE_CHECK(hz[20959] == 3.4375F);
    GRAFITE_CHECK(hz[24959] == 220);
    const auto wave = render("osc3", "audio", changed);
    double phase = 0;
    for (FrameCount i = 0; i < total; ++i) {
        GRAFITE_CHECK_NEAR(wave[i],
            std::sin(2 * std::numbers::pi_v<double> * phase), 1e-5);
        phase += hz[i] / rate;
        phase -= std::floor(phase);
    }
    for (const auto* id : {"osc1", "osc2", "noise"}) {
        const auto port = std::string(id) == "noise" ? "signal" : "audio";
        GRAFITE_CHECK(render(id, port) == render(id, port, changed));
    }
}

void check_modulation()
{
    Setup setup;
    setup.fixed3 = true;
    setup.low3 = true;
    setup.modulation = true;
    const auto osc = render("osc3", "audio", setup);
    const auto noise = render("noise", "signal", setup);
    const auto mix = render("mod_mix", "signal", setup);
    const auto wheel = render("notes", "wheel", setup);
    const auto weighted = render("mod_wheel", "signal", setup);
    const auto base1 = render("pitch1", "frequency", setup);
    const auto base2 = render("pitch2", "frequency", setup);
    const auto cv1 = render("pitch_mod_enable1", "audio", setup);
    const auto cv2 = render("pitch_mod_enable2", "audio", setup);
    const auto hz1 = render("pitch_mod1", "frequency", setup);
    const auto hz2 = render("pitch_mod2", "frequency", setup);
    const auto wave1 = render("osc1", "audio", setup);
    const auto wave2 = render("osc2", "audio", setup);
    const auto progress = [](FrameCount n, FrameCount start, FrameCount length) {
        return n < start ? 0.0 :
            static_cast<double>(std::min(n - start + 1, length)) / length;
    };
    double phase1 = 0, phase2 = 0, min_ratio = 10, max_ratio = 0;
    for (FrameCount n = 0; n < total; ++n) {
        const double alpha = 0.25 * progress(n, 12000, 960) +
            0.75 * progress(n, 16000, 960) - progress(n, 26000, 960);
        const double w = n < 4096 || (n >= 20000 && n < 24000) || n >= 40000 ?
            0.0 : n < 8192 ? 64.0 / 127 : 1.0;
        const double signal = (1 - alpha) * osc[n] + alpha * noise[n];
        GRAFITE_CHECK_NEAR(mix[n], signal, 2e-6);
        GRAFITE_CHECK_NEAR(wheel[n], w, 1e-7);
        GRAFITE_CHECK_NEAR(weighted[n], w * signal, 2e-6);
        const double depth1 = 12 - 6 * progress(n, 10000, 960);
        const double e1 = 1 - progress(n, 30000, 240);
        const double e2 = progress(n, 14000, 240);
        GRAFITE_CHECK_NEAR(cv1[n], w * signal * depth1 * e1, 3e-5);
        GRAFITE_CHECK_NEAR(cv2[n], w * signal * 7 * e2, 3e-5);
        GRAFITE_CHECK_NEAR(hz1[n], base1[n] * std::exp2(cv1[n] / 12.0), 2e-4);
        GRAFITE_CHECK_NEAR(hz2[n], base2[n] * std::exp2(cv2[n] / 12.0), 2e-4);
        if (w == 0 || e1 == 0) GRAFITE_CHECK(hz1[n] == base1[n]);
        if (w == 0 || e2 == 0) GRAFITE_CHECK(hz2[n] == base2[n]);
        if (n >= 8192 && n < 10000) {
            const double ratio = static_cast<double>(hz1[n]) / base1[n];
            min_ratio = std::min(min_ratio, ratio);
            max_ratio = std::max(max_ratio, ratio);
        }
        GRAFITE_CHECK_NEAR(wave1[n], std::sin(2 * std::numbers::pi_v<double> * phase1), 1e-5);
        GRAFITE_CHECK_NEAR(wave2[n], std::sin(2 * std::numbers::pi_v<double> * phase2), 1e-5);
        phase1 += hz1[n] / rate;
        phase2 += hz2[n] / rate;
        phase1 -= std::floor(phase1);
        phase2 -= std::floor(phase2);
    }
    // Raw modulation taps are unaffected by audible levels and switches.
    setup.source_switches = true;
    GRAFITE_CHECK(osc == render("osc3", "audio", setup));
    GRAFITE_CHECK(noise == render("noise", "signal", setup));
    GRAFITE_CHECK(hz1 == render("pitch_mod1", "frequency", setup));
    GRAFITE_CHECK(hz2 == render("pitch_mod2", "frequency", setup));
    // Default configuration remains strictly neutral.
    GRAFITE_CHECK(render("pitch1", "frequency") == render("pitch_mod1", "frequency"));
    GRAFITE_CHECK(render("pitch2", "frequency") == render("pitch_mod2", "frequency"));
    // The 5 Hz square crosses its cycle boundary at frame 9600.
    // The full-depth interval [8192,10000) covers both plateaus.
    GRAFITE_CHECK_NEAR(min_ratio, 0.5, 1e-6);
    GRAFITE_CHECK_NEAR(max_ratio, 2.0, 1e-6);
    std::cout << "pitch_mod_full_depth_min_ratio=" << min_ratio
              << " max_ratio=" << max_ratio << '\n';
}

void check_glide()
{
    Setup setup;
    setup.mode = Mode::performance;
    setup.glide = true;
    const auto pitch = render("notes", "frequency", setup);
    const auto gate = render("notes", "gate", setup);
    for (FrameCount n = first_note; n < overlap; ++n)
        GRAFITE_CHECK(pitch[n] == 440 && gate[n] == 1);
    for (FrameCount n = overlap; n < overlap + ramp; ++n) {
        const double expected = 440 + 440.0 * (n - overlap + 1) / ramp;
        GRAFITE_CHECK_NEAR(pitch[n], expected, 1e-4);
        GRAFITE_CHECK(gate[n] == 1);
    }
    GRAFITE_CHECK(pitch[overlap + ramp] == 880);
    GRAFITE_CHECK(gate[kill] == 0);
}

void check_retrigger()
{
    Setup setup;
    setup.mode = Mode::performance;
    for (unsigned policy : {1U, 2U}) {
        setup.retrigger = policy;
        const auto trigger = render("notes", "retrigger", setup);
        const auto gate = render("notes", "gate", setup);
        const auto amp = render("amp_env", "envelope", setup);
        const auto filter = render("filter_env", "envelope", setup);
        for (FrameCount i = 0; i < total; ++i) {
            const bool expected = i == overlap || i == lower_note ||
                (policy == 2 && (i == lower_up || i == return_note));
            GRAFITE_CHECK(trigger[i] == expected);
            if (expected) {
                GRAFITE_CHECK(gate[i] == 1);
                GRAFITE_CHECK_NEAR(amp[i], amp[i-1] + (1 - amp[i-1]) / 480.0, 1e-6);
                GRAFITE_CHECK_NEAR(filter[i], filter[i-1] + (1 - filter[i-1]) / 720.0, 1e-6);
            }
        }
        GRAFITE_CHECK(amp[kill] == 0 && filter[kill] == 0 && trigger[kill] == 0);
    }
}

void check_midi_and_envelopes()
{
    Setup setup;
    setup.mode = Mode::performance;
    const auto pitch = render("notes", "frequency", setup);
    const auto gate = render("notes", "gate", setup);
    const auto amp = render("amp_env", "envelope", setup);
    const auto filter = render("filter_env", "envelope", setup);
    const auto contour = render("contour", "signal", setup);
    const auto output = render("master", "audio", setup);

    for (FrameCount n = 0; n < total; ++n) {
        const bool held = (n >= first_note && n < pedal_off) ||
                          (n >= second_attack && n < kill);
        GRAFITE_CHECK(gate[n] == (held ? 1 : 0));
        double hz = 440;
        if (n >= overlap && n < return_note) hz = 880;
        if (n >= lower_note && n < lower_up) hz = 220;
        if (n >= bend && n < center) hz *= std::exp2(2.0 / 12);
        GRAFITE_CHECK_NEAR(pitch[n], hz, 1e-4);
        GRAFITE_CHECK_NEAR(contour[n], 2500.0 * filter[n], 2e-4);
        if (n < first_note || (n >= pedal_off + release_frames - 1 &&
            n < second_attack) || n >= kill) {
            GRAFITE_CHECK(amp[n] == 0 && filter[n] == 0 && output[n] == 0);
        }
    }
    const auto envelope = [&](const std::vector<Sample>& x,
                              FrameCount attack, FrameCount decay, double s) {
        GRAFITE_CHECK_NEAR(x[first_note], 1.0 / attack, 1e-7);
        GRAFITE_CHECK_NEAR(x[first_note + attack - 1], 1.0, 1e-7);
        GRAFITE_CHECK_NEAR(x[first_note + attack], 1 - (1 - s) / decay, 1e-6);
        GRAFITE_CHECK_NEAR(x[first_note + attack + decay - 1], s, 1e-7);
        for (FrameCount n = overlap; n < pedal_off; ++n)
            GRAFITE_CHECK_NEAR(x[n], s, 1e-7);
        GRAFITE_CHECK_NEAR(x[pedal_off], s * (1 - 1.0 / release_frames), 1e-6);
        GRAFITE_CHECK_NEAR(x[pedal_off + release_frames - 2],
                           s / release_frames, 1e-7);
        GRAFITE_CHECK(x[pedal_off + release_frames - 1] == 0);
        GRAFITE_CHECK_NEAR(x[second_attack], 1.0 / attack, 1e-7);
        GRAFITE_CHECK(x[kill] == 0);
    };
    envelope(amp, 480, 5760, 0.75);
    envelope(filter, 720, 12000, 0.25);
}

void check_shared_release_and_contour()
{
    for (double mode : {0.0, 1.0, 2.0}) {
        Setup setup;
        setup.mode = Mode::performance;
        setup.release_mode = mode;
        const auto amp = render("amp_env", "envelope", setup);
        const auto filter = render("filter_env", "envelope", setup);
        const auto contour = render("contour", "signal", setup);
        const auto audio = render("master", "audio", setup);
        const FrameCount a = mode == 0 ? 8640 : mode == 1 ? 240 : 5760;
        const FrameCount f = mode == 0 ? 8640 : mode == 1 ? 240 : 12000;
        for (FrameCount n = pedal_off; n < second_attack; ++n) {
            const double elapsed = static_cast<double>(n - pedal_off + 1);
            GRAFITE_CHECK_NEAR(amp[n], 0.75 * std::max(0.0, 1 - elapsed / a), 1e-6);
            GRAFITE_CHECK_NEAR(filter[n], 0.25 * std::max(0.0, 1 - elapsed / f), 1e-6);
            GRAFITE_CHECK_NEAR(contour[n], 2500.0 * filter[n], 2e-4);
            if (n >= pedal_off + a - 1) GRAFITE_CHECK(audio[n] == 0);
        }
        // In decay mode the filter tail may still be active when the
        // second note arrives: attack restarts from that actual level.
        GRAFITE_CHECK(amp[kill] == 0 && filter[kill] == 0 && audio[kill] == 0);
        std::cout << "instrument_release_mode=" << mode
                  << " amp_frames=" << a << " filter_frames=" << f << '\n';
    }
    Setup switched;
    switched.mode = Mode::performance;
    switched.release_switches = true;
    Setup decay = switched;
    decay.release_switches = false;
    decay.release_mode = 2;
    const auto policy = render("release_mode", "mode", switched);
    for (FrameCount n = 0; n < total; ++n)
        GRAFITE_CHECK(policy[n] == (n < pedal_off ? 0 :
            n < pedal_off + 100 ? 2 : 1));
    for (const std::string env : {"amp_env", "filter_env"})
        GRAFITE_CHECK(render(env, "envelope", switched) ==
                      render(env, "envelope", decay));

    // The musical contour remains an explicit nonnegative Hz depth;
    // zero disables it, without muting or changing the ADSR itself.
    Setup zero;
    zero.contour_depth = 0;
    Setup full;
    full.contour_depth = 12000;
    const auto neutral = render("contour", "signal", zero);
    const auto maximum = render("contour", "signal", full);
    const auto envelope = render("filter_env", "envelope", full);
    GRAFITE_CHECK(envelope == render("filter_env", "envelope", zero));
    for (FrameCount n = 0; n < total; ++n) {
        GRAFITE_CHECK(neutral[n] == 0);
        GRAFITE_CHECK_NEAR(maximum[n], 12000.0 * envelope[n], 0.001);
    }
}

double steady_rms(const std::vector<Sample>& x)
{
    return grafite::test::signal_metrics(
        std::span<const Sample>(x).last(24000)).rms;
}

void check_filter(unsigned note, double cutoff, double q)
{
    Setup setup;
    setup.mode = Mode::response;
    setup.note = note;
    setup.cutoff = cutoff;
    setup.q = q;
    setup.svf_reference = true;
    const auto in = render("mix", "signal", setup);
    const auto out = render("filter", "audio", setup);
    const double rms = steady_rms(in);
    GRAFITE_CHECK(rms > 0.05);
    const double hz = 440 * std::exp2((static_cast<double>(note) - 69) / 12);
    const double pi = std::numbers::pi_v<double>;
    const double r = std::tan(pi * hz / rate) / std::tan(pi * cutoff / rate);
    const double expected = 1 / std::hypot(1 - r * r, r / q);
    const double measured = steady_rms(out) / rms;
    GRAFITE_CHECK_NEAR(measured, expected, 0.003 * expected);
    std::cout << "svf_hz=" << hz << " cutoff=" << cutoff << " q=" << q
              << " measured=" << measured << " expected=" << expected << '\n';
}

void check_filter_modulation()
{
    Setup setup;
    setup.fixed3 = true;
    setup.low3 = true;
    setup.filter_modulation = true;
    setup.tracking_depth = 0.5;
    setup.svf_reference = true;
    setup.mode = Mode::performance;
    setup.glide = true;
    const auto hz = render("notes", "frequency", setup);
    const auto wheel = render("notes", "wheel", setup);
    const auto source = render("osc3", "audio", setup);
    const auto track = render("filter_tracking", "octaves", setup);
    const auto cv = render("filter_mod_enable", "audio", setup);
    const auto sum = render("cutoff_octaves", "signal", setup);
    const auto contour = render("contour", "signal", setup);
    const auto input = render("mix", "signal", setup);
    const auto output = render("filter", "audio", setup);
    const auto progress = [](FrameCount n, FrameCount start, FrameCount length) {
        return n < start ? 0.0 :
            static_cast<double>(std::min(n - start + 1, length)) / length;
    };

    // Independent TPT reference. Recompute coefficients at every sample,
    // with the envelope in Hz before the total logarithmic modulation.
    double ic1 = 0, ic2 = 0, min_cutoff = 20000, max_cutoff = 0;
    for (FrameCount n = 0; n < total; ++n) {
        const double k = 0.5 + 0.5 * progress(n, 14000, 960);
        const double d = 2 - progress(n, 10000, 960);
        const double e = 1 - progress(n, 32000, 240);
        const double expected_wheel = n >= 4096 && n < 30000 ? 1 : 0;
        GRAFITE_CHECK(wheel[n] == expected_wheel);
        GRAFITE_CHECK_NEAR(track[n], k * std::log2(hz[n] / 440.0), 1e-6);
        GRAFITE_CHECK_NEAR(cv[n], d * e * wheel[n] * source[n], 1e-6);
        GRAFITE_CHECK_NEAR(sum[n], cv[n] + track[n], 1e-6);
        const double cutoff = std::clamp(
            (600.0 + contour[n]) * std::pow(2.0, sum[n]), 5.0, 20000.0);
        min_cutoff = std::min(min_cutoff, cutoff);
        max_cutoff = std::max(max_cutoff, cutoff);
        const double g = std::tan(std::numbers::pi_v<double> * cutoff / rate);
        const double a = 1 / (1 + g * (g + 1 / 0.8));
        const double b = g * a;
        const double c = g * b;
        const double v = input[n] - ic2;
        const double bp = a * ic1 + b * v;
        const double lp = ic2 + b * ic1 + c * v;
        ic1 = 2 * bp - ic1;
        ic2 = 2 * lp - ic2;
        GRAFITE_CHECK_NEAR(output[n], lp, 2e-6);
    }
    GRAFITE_CHECK(min_cutoff < 600 && max_cutoff > 600);
    std::cout << "filter_modulated_min_cutoff_hz=" << min_cutoff
              << " max_cutoff_hz=" << max_cutoff << '\n';

    // Full keyboard tracking gives constant normalized response for
    // octave-separated notes when the contour is disabled.
    double reference = 0;
    for (unsigned note : {57U, 69U, 81U}) {
        Setup response;
        response.mode = Mode::response;
        response.note = note;
        response.cutoff = 440;
        response.q = 0.8;
        response.svf_reference = true;
        response.tracking_depth = 1;
        const double measured =
            steady_rms(render("filter", "audio", response)) /
            steady_rms(render("mix", "signal", response));
        GRAFITE_CHECK_NEAR(measured, 0.8, 0.003);
        if (reference) GRAFITE_CHECK_NEAR(measured, reference, 0.003);
        reference = measured;
        std::cout << "filter_tracking_note=" << note << " gain=" << measured << '\n';
    }

    // Verify that the production oversampled filter receives exactly
    // these same musical sources. Kernel math/aliasing has its own tests.
    setup.svf_reference = false;
    const auto actual = render("filter", "audio", setup);
    GRAFITE_CHECK(input == render("mix", "signal", setup));
    GRAFITE_CHECK(contour == render("contour", "signal", setup));
    GRAFITE_CHECK(sum == render("cutoff_octaves", "signal", setup));
    dsp::OversampledLadderNode direct(1, {600, 1, 1}, 0.02, 4);
    direct.prepare({rate, block, 256});
    AudioBuffer audio(1, block), hz_cv(1, block), k_cv(1, block),
        octave_cv(1, block), result_buffer(1, block);
    const std::array<ConstAudioBufferView, 4> inputs{
        audio.view(), hz_cv.view(), k_cv.view(), octave_cv.view()};
    std::array<AudioBufferView, 1> outputs{result_buffer.view()};
    const std::array<event::ConstEventBufferView, 1> events{};
    double maximum_error = 0;
    for (FrameCount n = 0; n < total; n += block) {
        for (FrameCount i = 0; i < block; ++i) {
            audio(0, i) = input[n + i];
            hz_cv(0, i) = contour[n + i];
            octave_cv(0, i) = sum[n + i];
        }
        direct.process(ProcessContext(block, n, inputs, outputs, events, {}));
        for (FrameCount i = 0; i < block; ++i) {
            const double error = std::abs(
                static_cast<double>(actual[n + i]) - result_buffer(0, i));
            GRAFITE_CHECK(error < 2e-6);
            maximum_error = std::max(maximum_error, error);
        }
    }
    std::cout << "instrument_ladder_modulation_reference_max_error="
              << maximum_error << '\n';
    setup.source_switches = true;
    GRAFITE_CHECK(sum == render("cutoff_octaves", "signal", setup));
    const auto neutral = render("cutoff_octaves", "signal");
    GRAFITE_CHECK(std::all_of(neutral.begin(), neutral.end(),
                              [](Sample v) { return v == 0; }));

    // Both pitch destinations, filter destination and noise blend active.
    Setup combined;
    combined.fixed3 = true;
    combined.low3 = true;
    combined.modulation = true;
    combined.filter_modulation = true;
    combined.tracking_depth = 1;
    const auto mixed = render("mod_wheel", "signal", combined);
    const auto filter_cv = render("filter_mod_enable", "audio", combined);
    const auto pitch_cv1 = render("pitch_mod_enable1", "audio", combined);
    const auto pitch_cv2 = render("pitch_mod_enable2", "audio", combined);
    for (FrameCount n = 0; n < total; ++n) {
        GRAFITE_CHECK_NEAR(filter_cv[n], mixed[n] *
            (2 - progress(n, 10000, 960)) *
            (1 - progress(n, 32000, 240)), 1e-6);
        GRAFITE_CHECK_NEAR(pitch_cv1[n], mixed[n] *
            (12 - 6 * progress(n, 10000, 960)) *
            (1 - progress(n, 30000, 240)), 3e-5);
        GRAFITE_CHECK_NEAR(pitch_cv2[n], mixed[n] * 7 *
            progress(n, 14000, 240), 3e-5);
    }
    double combined_ns = 0, default_ns = 0;
    const auto result = grafite::test::signal_metrics(
        render("master", "audio", combined, &combined_ns));
    (void)render("master", "audio", {}, &default_ns);
    std::cout << "instrument_default_ns_per_sample=" << default_ns
              << " combined_modulation_ns_per_sample=" << combined_ns << '\n';
    GRAFITE_CHECK(result.nonfinite == 0 && result.rms > 0.0001 &&
                  result.peak < 0.2);
    std::cout << "combined_modulation_peak=" << result.peak
              << " rms=" << result.rms << '\n';
}

// The actual shipped 4x ladder: compare normalized steady sine gain
// against the small-signal four-pole transfer at the internal rate.
void check_ladder_response()
{
    for (double k : {0.0, 2.0, 3.0}) {
        for (unsigned note : {57U, 69U, 81U}) {
            Setup setup;
            setup.mode = Mode::response;
            setup.note = note;
            setup.cutoff = 440;
            setup.resonance = k;
            setup.drive = 0.25;
            // Reduce the external signal to stay well within the linear
            // regime even at k=3; the loud-drive test is separate.
            setup.response_level = 0.25;
            setup.tracking_depth = 1;
            const auto x = render("mix", "signal", setup);
            const auto y = render("filter", "audio", setup);
            const double measured = steady_rms(y) / steady_rms(x);
            const double expected = setup.drive / (4 - k);
            GRAFITE_CHECK_NEAR(measured, expected, 0.005 * expected);
            std::cout << "instrument_ladder_tracking_note=" << note
                      << " resonance=" << k << " gain=" << measured
                      << " expected_small_signal=" << expected << '\n';
        }
    }

    Setup setup;
    setup.mode = Mode::response;
    setup.cutoff = 600;
    setup.resonance = 0;
    setup.drive = 0.25;
    for (unsigned note : {69U, 105U}) {
        setup.note = note;
        const double hz = 440 * std::exp2((static_cast<double>(note) - 69) / 12);
        const double internal_rate = 4 * rate;
        const double r = std::tan(std::numbers::pi_v<double> * hz / internal_rate) /
            std::tan(std::numbers::pi_v<double> * setup.cutoff / internal_rate);
        const double expected = setup.drive / std::pow(1 + r * r, 2);
        const double measured = steady_rms(render("filter", "audio", setup)) /
            steady_rms(render("mix", "signal", setup));
        GRAFITE_CHECK_NEAR(measured, expected, 0.005 * expected);
        std::cout << "instrument_ladder_hz=" << hz
                  << " measured=" << measured << " expected=" << expected << '\n';
    }

    setup.note = 69;
    setup.cutoff = 3000;
    setup.drive = 1;
    const double quiet = steady_rms(render("filter", "audio", setup));
    setup.drive = 8;
    const double loud = steady_rms(render("filter", "audio", setup));
    GRAFITE_CHECK(quiet > 0.01 && loud / quiet > 5 && loud / quiet < 7.99);
    std::cout << "instrument_ladder_drive_8_to_1_rms=" << loud / quiet << '\n';
}

void check_sources()
{
    Setup changed;
    changed.source_switches = true;
    const auto oscillator = render("osc3", "audio");
    GRAFITE_CHECK(oscillator == render("osc3", "audio", changed));
    const auto noise = render("noise", "signal");
    GRAFITE_CHECK(noise == render("noise", "signal", changed));
    const auto level = render("level3", "audio", changed);
    const auto enabled = render("enable3", "audio", changed);
    const auto noise_enabled = render("enable_noise", "audio", changed);
    for (FrameCount i = 0; i < total; ++i) {
        if (i < 12000 || i >= 18240) GRAFITE_CHECK(enabled[i] == level[i]);
        if (i >= 12240 && i < 18000) {
            GRAFITE_CHECK(enabled[i] == 0);
            GRAFITE_CHECK(noise_enabled[i] == 0.5F * noise[i]);
        }
        if (i < 12000 || i >= 18240) GRAFITE_CHECK(noise_enabled[i] == 0);
        if (i >= 15000) GRAFITE_CHECK(level[i] == 0.5F * oscillator[i]);
    }
    Setup all;
    all.all_sources = true;
    const auto mixer = grafite::test::signal_metrics(render("mix", "signal", all));
    const auto filtered = grafite::test::signal_metrics(render("filter", "audio", all));
    const auto output = grafite::test::signal_metrics(render("master", "audio", all));
    GRAFITE_CHECK(mixer.rms > 0.01 && mixer.peak <= 4.0 / 12 + 1e-6);
    GRAFITE_CHECK(filtered.rms > 0.01 && filtered.peak < 1);
    GRAFITE_CHECK(output.rms > 0.0001 && output.peak < 0.2);
    std::cout << "four_source_mixer_peak=" << mixer.peak
              << " four_source_filter_peak=" << filtered.peak
              << " four_source_output_peak=" << output.peak << '\n';
}

void check_headroom()
{
    const auto patch = grafite::test::signal_metrics(render("master", "audio"));
    GRAFITE_CHECK(patch.rms > 0.0001 && patch.peak < 0.2);
    Setup setup;
    setup.mode = Mode::stress;
    setup.cutoff = 440;
    // Preserve the historical SVF overload fixture, separately from
    // the nonlinear ladder whose saturation changes the amplitude law.
    setup.q = 4;
    setup.svf_reference = true;
    const auto quiet = grafite::test::signal_metrics(render("master", "audio", setup));
    setup.master = 4;
    const auto hot = grafite::test::signal_metrics(render("master", "audio", setup));
    GRAFITE_CHECK(quiet.peak > 0.1 && quiet.peak < 0.5);
    GRAFITE_CHECK(hot.peak > 1);
    GRAFITE_CHECK_NEAR(hot.peak / quiet.peak, 50, 1e-3);
    std::cout << "default_peak=" << patch.peak << " default_rms=" << patch.rms
              << " svf_reference_stress_peak=" << quiet.peak
              << " svf_reference_overload_peak=" << hot.peak << '\n';
    setup.svf_reference = false;
    setup.cutoff = 18000;
    setup.resonance = 0;
    setup.drive = 8;
    setup.master = 0.08;
    const auto ladder_quiet = grafite::test::signal_metrics(
        render("master", "audio", setup));
    setup.master = 4;
    const auto ladder_hot = grafite::test::signal_metrics(
        render("master", "audio", setup));
    GRAFITE_CHECK(ladder_quiet.nonfinite == 0 &&
                  ladder_quiet.peak > 0.03 && ladder_quiet.peak < 0.2);
    GRAFITE_CHECK(ladder_hot.nonfinite == 0 && ladder_hot.peak > 1);
    GRAFITE_CHECK_NEAR(ladder_hot.peak / ladder_quiet.peak, 50, 1e-3);
    std::cout << "ladder_stress_peak=" << ladder_quiet.peak
              << " ladder_overload_peak=" << ladder_hot.peak << '\n';
    // Conservative application range: bounded ladder junction, FIR
    // overshoot, envelope <=1 and master <=0.2. Test high drive
    // and both subcritical and supercritical resonance explicitly.
    setup.master = 0.2;
    double max_peak = 0;
    for (double cutoff : {20.0, 440.0, 18000.0}) {
        setup.cutoff = cutoff;
        for (double k : {0.0, 3.8, 6.0}) {
            setup.resonance = k;
            const auto stats = grafite::test::signal_metrics(
                render("master", "audio", setup));
            GRAFITE_CHECK(stats.nonfinite == 0 && stats.peak < 0.6);
            max_peak = std::max(max_peak, stats.peak);
        }
    }
    std::cout << "ladder_musical_domain_stress_max_peak=" << max_peak << '\n';
}

} // namespace

int main()
{
    check_tuning();
    check_independent_frequency();
    check_modulation();
    check_glide();
    check_retrigger();
    check_midi_and_envelopes();
    check_shared_release_and_contour();
    check_filter(69, 600, 0.8);
    check_filter(105, 600, 0.8);
    check_filter(69, 440, 4);
    check_filter_modulation();
    check_ladder_response();
    check_sources();
    check_headroom();
    return 0;
}
