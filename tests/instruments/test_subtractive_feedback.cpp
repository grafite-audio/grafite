// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../support/signal_metrics.hpp"
#include "subtractive_feedback_fixture.hpp"
#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/preset.hpp"
#include "grafite/session/preset_file.hpp"
#include "grafite/session/session_file.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

using namespace grafite;
namespace sess = grafite::session;

namespace {

constexpr FrameCount delay = 512;
constexpr FrameCount start = 137;
constexpr FrameCount kill = 7001;
constexpr FrameCount restart = kill + 257;
constexpr FrameCount final_kill = 13001;
constexpr FrameCount total = 14336;

struct Timeline {
    FrameCount first_end = kill;
    FrameCount next_note = restart;
    FrameCount last_kill = final_kill;
    FrameCount end = total;
    // The standard timeline uses two CC120 events. The longer musical
    // case lets the first note release naturally before the next note.
    bool natural_release = false;
};
constexpr Timeline standard{};
constexpr Timeline sustained{48001, 60001, 96001, 97536, true};
constexpr FrameCount release_frames = 8640; // 180 ms at 48 kHz

constexpr std::array<FrameCount, 1> regular{512};
constexpr std::array<FrameCount, 5> irregular{127, 512, 1, 63, 241};

struct Fixture {
    sess::ModuleCatalog catalog;
    sess::SessionDefinition definition;
    Fixture()
    {
        sess::register_builtin_provider(catalog);
        definition = sess::load_session(
            "examples/instruments/subtractive/subtractive.session.json",
            catalog.registry());
    }
};

void config(sess::SessionDefinition& d, const std::string& module,
            const std::string& key, double value)
{
    for (auto& m : d.graphs.at(0).modules)
        if (m.identity.id == module) { m.config[key] = value; return; }
    GRAFITE_CHECK(false);
}

void tap(sess::SessionDefinition& d, const std::string& id,
         const std::string& module, const std::string& port)
{
    auto& g = d.graphs.at(0);
    g.audio_outputs.push_back({{id, ""}, 1});
    g.audio_output_connections.push_back({{module, port}, id});
    d.audio_outputs.push_back({{id, ""}, {"voice", id}});
}

struct MusicalPoint {
    double cutoff;
    double resonance;
    double drive;
};

struct Setup {
    double level = 0;
    bool enabled = false;
    bool scheduled = false;
    double master = 0.08;
    bool overload = false;
    bool legacy = false;
    bool external = true;
    std::optional<MusicalPoint> combined = std::nullopt;
};

struct Trace {
    std::vector<Sample> main, amp, send, returned, mix;
};

void configure(sess::SessionDefinition& d, Setup s)
{
    if (s.legacy) test::remove_subtractive_feedback(d);
    else {
        config(d, "feedback_level", "initial_gain", s.level);
        config(d, "enable_feedback", "enabled", s.enabled ? 1 : 0);
    }
    config(d, "master", "initial_gain", s.master);
    if (s.external) {
        config(d, "external_level", "initial_gain", s.overload ? 4 : 0.5);
        config(d, "enable_external", "enabled", 1);
    }
    if (s.overload) {
        for (const auto* id : {"level1", "level2", "level3", "noise_level"})
            config(d, id, "initial_gain", 4);
        config(d, "enable_noise", "enabled", 1);
        config(d, "filter", "resonance", 6);
        config(d, "filter", "drive", 8);
        config(d, "filter", "cutoff", 5000);
    }
    if (s.combined) {
        // Maximum musical source gains and modulation depths, not the
        // generic overload gains. The external waveform remains bounded.
        for (const auto* id : {"level1", "level2", "level3", "noise_level",
                              "external_level"})
            config(d, id, "initial_gain", 1);
        config(d, "enable_noise", "enabled", 1);
        config(d, "filter", "cutoff", s.combined->cutoff);
        config(d, "filter", "resonance", s.combined->resonance);
        config(d, "filter", "drive", s.combined->drive);
        config(d, "amp_env", "sustain", 1);
        config(d, "amp_env", "release", 0.18);
        config(d, "contour", "initial", 0);
        config(d, "osc3_frequency", "mode", 1);
        config(d, "osc3_frequency", "frequency", 640);
        config(d, "osc3_frequency", "range", 1); // 10 Hz modulation
        config(d, "mod_mix", "mix", 0.5);
        for (const auto* id : {"pitch_mod_depth1", "pitch_mod_depth2"})
            config(d, id, "initial", 12);
        for (const auto* id : {"pitch_mod_enable1", "pitch_mod_enable2",
                              "filter_mod_enable"})
            config(d, id, "enabled", 1);
        config(d, "filter_mod_depth", "initial", 4);
        config(d, "filter_tracking", "depth", 1);
    }
    if (!s.legacy) {
        // Test-only ports; the shipped driver still has exactly one input
        // and one output. The real delayed route remains connected.
        tap(d, "tap_amp", "amp", "audio");
        d.audio_outputs.push_back({{"tap_send", ""}, {"voice", "feedback_send"}});
        tap(d, "tap_return", "enable_feedback", "audio");
        tap(d, "tap_mix", "mix", "signal");
    }
}

Sample stimulus(FrameCount n, const Setup& s)
{
    if (s.overload) {
        if (n % 11 == 0) return std::numeric_limits<Sample>::quiet_NaN();
        if (n % 13 == 0) return std::numeric_limits<Sample>::infinity();
        return n % 17 < 8 ? std::numeric_limits<Sample>::max() :
            -std::numeric_limits<Sample>::max();
    }
    if (s.combined)
        return static_cast<Sample>(0.85 * std::sin(
            2 * std::numbers::pi * 440 * n / 48000) + 0.15 * std::sin(
            2 * std::numbers::pi * 997 * n / 48000));
    return static_cast<Sample>(0.25 * std::sin(
        2 * std::numbers::pi * 440 * n / 48000));
}

void submit(sess::BuiltSession& built, const std::string& input,
            const std::string& key, FrameCount frame, double value)
{
    auto id = built.resolved.parameter({"voice", input, key}).id;
    GRAFITE_CHECK(built.runtime.event_queues.at(input + "_control")->submit(
        frame, event::ParameterEvent::make(0, id, value)) ==
        event::SubmitResult::accepted);
}

Trace run(sess::BuiltSession& built, std::span<const FrameCount> partition,
          Setup s, FrameCount end = total, Timeline life = standard)
{
    auto& notes = *built.runtime.event_queues.at("keyboard");
    const auto midi = [&](FrameCount frame, unsigned status, unsigned a,
                          unsigned b) {
        GRAFITE_CHECK(notes.submit(frame, event::MidiEvent::make(0, status, a, b))
                      == event::SubmitResult::accepted);
    };
    midi(start, 0x90, 69, 100);
    if (s.combined) {
        // Vary wheel and pitch while the feedback loop is active.
        midi(348, 0xb0, 1, 127);
        midi(1711, 0xe0, 127, 127);
        midi(3901, 0xb0, 1, 64);
    }
    if (life.natural_release) midi(life.first_end, 0x80, 69, 0);
    else midi(life.first_end, 0xb0, 120, 0);
    midi(life.next_note, 0x90, s.combined ? 81 : 69, 100);
    if (s.combined) {
        midi(life.next_note + 701, 0xe0, 0, 64);
        midi(life.next_note + 1301, 0xb0, 1, 127);
        submit(built, "contour", "depth", 801, 12000);
        submit(built, "contour", "depth", 4401, 0);
        submit(built, "contour", "depth", life.next_note + 521, 4000);
        submit(built, "mod_mix", "mix", 2503, 1);
        submit(built, "mod_mix", "mix", life.next_note + 121, 0.5);
        submit(built, "filter_mod_depth", "depth", 2501, 1);
        submit(built, "filter_mod_depth", "depth", 4701, 4);
    }
    midi(life.last_kill, 0xb0, 120, 0);
    if (s.scheduled) {
        submit(built, "feedback_level", "gain", 123, 4);
        submit(built, "enable_feedback", "enabled", 1201, 1);
        submit(built, "feedback_level", "gain", 3003, 0.5);
        submit(built, "enable_feedback", "enabled", 5001, 0);
    }
    AudioBuffer input(1, delay), main(1, delay), amp(1, delay),
        send(1, delay), returned(1, delay), mix(1, delay);
    const std::array<ConstAudioBufferView, 1> in{input.view()};
    std::array<AudioBufferView, 5> out{
        main.view(), amp.view(), send.view(), returned.view(), mix.view()};
    auto& host = *built.runtime.host;
    Trace trace;
    const auto collect = [](std::vector<Sample>& v, const AudioBuffer& b,
                            FrameCount n) {
        v.insert(v.end(), b.channel(0), b.channel(0) + n);
    };
    std::size_t next = 0;
    for (FrameCount n = 0; n < end;) {
        const auto frames = std::min(partition[next++ % partition.size()], end - n);
        for (FrameCount i = 0; i < frames; ++i)
            input(0, i) = stimulus(n + i, s);
        host.processor().process(in, std::span(out).first(s.legacy ? 1 : 5), frames);
        collect(trace.main, main, frames);
        if (!s.legacy) {
            collect(trace.amp, amp, frames);
            collect(trace.send, send, frames);
            collect(trace.returned, returned, frames);
            collect(trace.mix, mix, frames);
        }
        n += frames;
    }
    GRAFITE_CHECK(host.stopped_frame_position() == end);
    return trace;
}

Trace render(std::span<const FrameCount> partition, Setup setup,
             bool check_reset = false, FrameCount prepared_max = delay,
             Timeline life = standard)
{
    Fixture f;
    configure(f.definition, setup);
    f.definition.processing.max_block_size = prepared_max;
    const sess::SessionBuilder builder(f.catalog.registry(), f.catalog.contracts());
    auto built = builder.build(f.definition);
    if (check_reset) {
        // Reset while the delay history and the filter contain energy.
        const auto seeded = run(built, partition, setup, 2048, life);
        GRAFITE_CHECK(test::signal_metrics(
            std::span(seeded.send).last(delay)).peak > 0);
        built.runtime.host->reset();
    }
    return run(built, partition, setup, life.end, life);
}

Sample clamp(Sample x)
{
    return std::isfinite(x) ? std::clamp(x, -1.0F, 1.0F) : 0.0F;
}

void check_equal(const Trace& a, const Trace& b)
{
    GRAFITE_CHECK(a.main == b.main && a.amp == b.amp && a.send == b.send &&
                  a.returned == b.returned && a.mix == b.mix);
}

void check_finite(const Trace& t, double mixer_bound, Timeline life = standard)
{
    GRAFITE_CHECK(t.main.size() == life.end);
    const auto silent_from = life.first_end +
        (life.natural_release ? release_frames + 1 : 0);
    for (FrameCount n = 0; n < life.end; ++n) {
        GRAFITE_CHECK(std::isfinite(t.main[n]) && std::isfinite(t.amp[n]));
        GRAFITE_CHECK(t.send[n] == clamp(t.amp[n]));
        GRAFITE_CHECK(std::abs(t.returned[n]) <= 1);
        GRAFITE_CHECK(std::isfinite(t.mix[n]) && std::abs(t.mix[n]) <= mixer_bound + 1e-6);
        if (n < start || (n >= silent_from && n < life.next_note) ||
            n >= life.last_kill) {
            GRAFITE_CHECK(t.main[n] == 0 && t.send[n] == 0);
        }
        if (n >= life.last_kill + delay ||
            (n >= silent_from + delay && n < life.next_note))
            GRAFITE_CHECK(t.returned[n] == 0);
    }
}

void check_preset()
{
    Fixture f;
    const sess::SessionBuilder builder(f.catalog.registry(), f.catalog.contracts());
    auto previous = f.definition;
    test::remove_subtractive_feedback(previous);
    auto old = builder.build(previous);
    const auto legacy = sess::capture_applied_preset(old, "voice", {"previous", ""});
    GRAFITE_CHECK(legacy.parameters.size() == 53);
    const auto upgraded = sess::with_preset(f.definition, builder, "voice", legacy);
    auto restored = builder.build(upgraded);
    AudioBuffer input(1, delay), output(1, delay);
    const std::array<ConstAudioBufferView, 1> in{input.view()};
    std::array<AudioBufferView, 1> out{output.view()};
    restored.runtime.host->processor().process(in, out, delay);
    auto check_values = [](const auto& values, double gain, double enabled) {
        unsigned found = 0;
        for (const auto& v : values) {
            if (v.input == "feedback_level" || v.input == "enable_feedback") {
                GRAFITE_CHECK(v.value == (v.input == "feedback_level" ? gain : enabled));
                ++found;
            }
        }
        GRAFITE_CHECK(found == 2);
    };
    check_values(sess::capture_applied_state(restored), 0, 0);
    submit(restored, "feedback_level", "gain", delay, 3.25);
    submit(restored, "enable_feedback", "enabled", delay + 1, 1);
    restored.runtime.host->processor().process(in, out, delay);
    const auto preset = sess::capture_applied_preset(restored, "voice", {"feedback", ""});
    GRAFITE_CHECK(preset.parameters.size() == 55);
    const auto decoded = sess::deserialize_preset(sess::serialize_preset(preset));
    auto recalled = builder.build(sess::with_preset(f.definition, builder, "voice", decoded));
    recalled.runtime.host->processor().process(in, out, delay);
    check_values(sess::capture_applied_state(recalled), 3.25, 1);
    // Session persistence carries the fixed route and controls, not history.
    const auto roundtrip = sess::deserialize_session(
        sess::serialize_session(f.definition), f.catalog.registry());
    GRAFITE_CHECK(roundtrip.delayed_audio_connections.size() == 1);
    const auto& route = roundtrip.delayed_audio_connections.at(0);
    GRAFITE_CHECK(route.source.graph == "voice" && route.source.port == "feedback_send");
    GRAFITE_CHECK(route.destination.graph == "voice" && route.destination.port == "feedback_return");
    GRAFITE_CHECK(route.delay_frames == delay);
    GRAFITE_CHECK(roundtrip.audio_inputs.size() == 1 && roundtrip.audio_outputs.size() == 1);
    GRAFITE_CHECK(roundtrip.graphs.at(0).modules.size() == 52 &&
                  roundtrip.event_inputs.size() == 40);
    (void)builder.build(roundtrip);
    auto oversized = roundtrip;
    oversized.processing.max_block_size = delay + 1;
    bool rejected = false;
    try {
        (void)builder.build(oversized);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
}

void check_combined()
{
    // Sweep selected musical operating points, including the nominal
    // ladder threshold k=4 and the supercritical end of the range.
    // These are finite stress trajectories, not a proof over all patches.
    double max_main = 0, max_mix = 0, max_return = 0, max_audition = 0;
    unsigned cases = 0;
    const auto check_point = [&](MusicalPoint point, double gain, Timeline life) {
        const Setup setup{.level = gain, .enabled = true, .master = 0.2,
                          .combined = point};
        const auto a = render(regular, setup, false, delay, life);
        const auto b = render(irregular, setup, false, delay, life);
        check_equal(a, b);
        check_finite(a, 6.0 / 12, life);
        for (FrameCount n = 0; n < life.end; ++n) {
            const auto expected = n < delay ? 0 :
                clamp(static_cast<Sample>(gain) * a.send[n - delay]);
            GRAFITE_CHECK(a.returned[n] == expected);
        }
        // The application extends only the post-loop master ceiling.
        // Confirm the internal trajectory is exactly unchanged and the
        // new endpoint remains partition independent at every point.
        auto audition = setup;
        audition.master = 0.8;
        const auto louder = render(regular, audition, false, delay, life);
        check_equal(louder, render(irregular, audition, false, delay, life));
        check_finite(louder, 6.0 / 12, life);
        GRAFITE_CHECK(louder.amp == a.amp && louder.send == a.send &&
                      louder.returned == a.returned && louder.mix == a.mix);
        for (FrameCount n = 0; n < life.end; ++n)
            GRAFITE_CHECK_NEAR(louder.main[n], 4 * a.main[n], 1e-6);
        const auto audition_peak = test::signal_metrics(louder.main).peak;
        GRAFITE_CHECK(audition_peak > 1e-5 && audition_peak < 0.85);
        max_audition = std::max(max_audition, audition_peak);
        const auto main = test::signal_metrics(a.main);
        const auto mix = test::signal_metrics(a.mix);
        const auto returned = test::signal_metrics(a.returned);
        GRAFITE_CHECK(main.peak > 1e-5 && main.peak < 0.6);
        GRAFITE_CHECK(returned.peak > 1e-5 && returned.peak <= 1);
        max_main = std::max(max_main, main.peak);
        max_mix = std::max(max_mix, mix.peak);
        max_return = std::max(max_return, returned.peak);
        ++cases;
        if (life.natural_release) {
            const auto tail = test::signal_metrics(std::span(a.main).subspan(
                life.first_end, 480));
            const auto late_tail = test::signal_metrics(std::span(a.main).subspan(
                life.first_end + release_frames - 480, 480));
            GRAFITE_CHECK(tail.peak > 1e-5 && late_tail.peak > 1e-5);
            std::cout << "feedback_sustained_frames=" << life.end
                      << " feedback_release_tail_peak=" << tail.peak
                      << " feedback_late_release_tail_peak=" << late_tail.peak
                      << " feedback_sustained_output_peak=" << main.peak << '\n';
        }
    };
    for (double cutoff : {20.0, 440.0, 18000.0})
        for (double resonance : {0.0, 3.8, 4.0, 6.0})
            for (double drive : {0.25, 8.0})
                check_point({cutoff, resonance, drive}, 4, standard);
    check_point({3000, 3, 1}, 1, standard);
    check_point({440, 6, 8}, 4, sustained);
    std::cout << "feedback_combined_cases=" << cases
              << " feedback_combined_partition_max_error=0"
              << " feedback_combined_mixer_max_peak=" << max_mix
              << " feedback_combined_return_max_peak=" << max_return
              << " feedback_combined_output_max_peak=" << max_main
              << " feedback_master_0_8_max_peak=" << max_audition << '\n';
}

} // namespace

int main()
{
    check_preset();
    const auto defaults = render(regular, {.external = false});
    GRAFITE_CHECK(defaults.main ==
        render(regular, {.legacy = true, .external = false}).main);
    const auto off = render(regular, {});
    GRAFITE_CHECK(off.main == render(regular, {.legacy = true}).main);
    check_equal(off, render(irregular, {}));
    GRAFITE_CHECK(off.main == render(regular, {.level = 4}).main);
    GRAFITE_CHECK(off.main == render(regular, {.enabled = true}).main);
    const Setup active{.level = 4, .enabled = true};
    const auto on = render(regular, active, true);
    check_equal(on, render(irregular, active));
    constexpr std::array<FrameCount, 3> smaller{127, 1, 63};
    check_equal(on, render(smaller, active, false, 127));
    constexpr std::array<FrameCount, 1> single{1};
    check_equal(on, render(single, active, false, 1));
    check_finite(on, 6.0 / 12);
    double difference = 0;
    for (FrameCount n = 0; n < total; ++n) {
        const auto expected = n < delay ? 0 : clamp(4 * on.send[n - delay]);
        GRAFITE_CHECK(on.returned[n] == expected);
        if (n < start + delay) GRAFITE_CHECK(on.main[n] == off.main[n]);
        difference += std::abs(on.main[n] - off.main[n]);
        if (n >= final_kill + delay) GRAFITE_CHECK(on.returned[n] == 0);
    }
    GRAFITE_CHECK(difference > 0.01);
    GRAFITE_CHECK(test::signal_metrics(
        std::span(on.returned).subspan(kill, restart - kill)).peak > 0);

    const auto muted = render(regular, {.level = 4, .enabled = true, .master = 0});
    GRAFITE_CHECK(muted.send == on.send && muted.returned == on.returned &&
                  muted.mix == on.mix);
    GRAFITE_CHECK(test::signal_metrics(muted.main).peak == 0);

    const auto changed = render(regular, {.scheduled = true});
    check_equal(changed, render(irregular, {.scheduled = true}));
    for (FrameCount n = 0; n < total; ++n) {
        // Independent formula for the 960-frame level and 240-frame
        // switch ramps, including the event sample and final sample.
        const auto ramp = [n](FrameCount frame, FrameCount length) {
            return n < frame ? 0.0 :
                std::min(1.0, double(n - frame + 1) / length);
        };
        const auto level = 4 * ramp(123, 960) - 3.5 * ramp(3003, 960);
        const auto enable = ramp(1201, 240) - ramp(5001, 240);
        const auto source = n < delay ? 0 : changed.send[n - delay];
        const auto expected = clamp(static_cast<Sample>(level) * source) * enable;
        GRAFITE_CHECK_NEAR(changed.returned[n], expected, 1e-6);
        if (n < 1201 || n >= 5240) GRAFITE_CHECK(changed.returned[n] == 0);
    }
    GRAFITE_CHECK(test::signal_metrics(changed.returned).peak > 0);

    const auto hot = render(regular, {.level = 4, .enabled = true,
                                     .master = 4, .overload = true});
    check_equal(hot, render(irregular, {.level = 4, .enabled = true,
                                       .master = 4, .overload = true}));
    check_finite(hot, 21.0 / 12);
    const auto hot_return = test::signal_metrics(hot.returned);
    GRAFITE_CHECK(hot_return.peak == 1);
    // Deliberate overload, not a clipping or acoustic safety bound.
    GRAFITE_CHECK(test::signal_metrics(hot.main).peak < 8);
    std::cout << "feedback_delay_frames=" << delay
              << " feedback_partition_max_error=0"
              << "\nfeedback_output_difference_l1=" << difference
              << " feedback_return_peak=" << test::signal_metrics(on.returned).peak
              << "\nfeedback_overload_return_peak=" << hot_return.peak
              << " feedback_overload_mixer_peak=" << test::signal_metrics(hot.mix).peak
              << " feedback_overload_output_peak=" << test::signal_metrics(hot.main).peak
              << '\n';
    check_combined();
}
