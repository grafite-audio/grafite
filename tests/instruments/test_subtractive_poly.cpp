// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../support/signal_metrics.hpp"
#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/preset.hpp"
#include "grafite/session/preset_json.hpp"
#include "grafite/session/session_file.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numbers>
#include <set>
#include <span>
#include <string>
#include <vector>

using namespace grafite;
namespace sess = grafite::session;

namespace {
constexpr FrameCount sample_rate = 48000;
constexpr FrameCount start = 137;
constexpr FrameCount length = 20000;
constexpr std::array<FrameCount, 1> regular{512};
constexpr std::array<FrameCount, 5> irregular{127, 512, 1, 63, 241};
constexpr std::array<const char*, 5> mono_only{
    "articulation", "external_level", "enable_external",
    "feedback_level", "enable_feedback"};

struct Fixture {
    sess::ModuleCatalog catalog;
    sess::SessionDefinition mono, poly;
    Fixture()
    {
        sess::register_builtin_provider(catalog);
        mono = sess::load_session(
            "examples/instruments/subtractive/subtractive.session.json", catalog.registry());
        poly = sess::load_session(
            "examples/instruments/subtractive/subtractive_poly.session.json", catalog.registry());
    }
    auto builder() const
    { return sess::SessionBuilder(catalog.registry(), catalog.contracts()); }
};

struct Midi {
    FrameIndex frame;
    unsigned status, first, second;
};
struct Control {
    FrameIndex frame;
    const char* key;
    double value;
};
struct Render {
    std::vector<Sample> samples;
    double ns_per_sample = 0;
    std::vector<sess::ParameterValue> applied;
};

void initial(sess::SessionDefinition& d, const char* key, double value)
{
    auto& targets = d.parameter_state;
    const auto it = std::find_if(targets.begin(), targets.end(), [&](const auto& p) {
        return p.parameter == key;
    });
    if (it != targets.end()) it->value = value;
    else targets.push_back({"voice", "parameters", key, value});
}

Render render(const Fixture& f, const sess::SessionDefinition& d,
              std::span<const Midi> midi, std::span<const Control> controls = {},
              std::span<const FrameCount> blocks = regular, FrameCount frames = length)
{
    auto built = f.builder().build(d);
    auto& keys = *built.runtime.event_queues.at("keyboard");
    auto& params = *built.runtime.event_queues.at("parameter_control");
    for (const auto& m : midi)
        GRAFITE_CHECK(keys.submit(m.frame, event::MidiEvent::make(
            0, m.status, m.first, m.second)) == event::SubmitResult::accepted);
    for (const auto& c : controls) {
        const auto id = built.resolved.parameter({"voice", "parameters", c.key}).id;
        GRAFITE_CHECK(params.submit(c.frame, event::ParameterEvent::make(
            0, id, c.value)) == event::SubmitResult::accepted);
    }
    AudioBuffer output(1, d.processing.max_block_size);
    const std::array<ConstAudioBufferView, 0> in{};
    std::array<AudioBufferView, 1> out{output.view()};
    auto& host = *built.runtime.host;
    Render result;
    result.samples.reserve(frames);
    auto elapsed = std::chrono::nanoseconds::zero();
    std::size_t next = 0;
    for (FrameCount n = 0; n < frames;) {
        const auto size = std::min(blocks[next++ % blocks.size()], frames - n);
        const auto begin = std::chrono::steady_clock::now();
        host.processor().process(in, out, size);
        elapsed += std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - begin);
        result.samples.insert(result.samples.end(), output.channel(0),
                              output.channel(0) + size);
        n += size;
    }
    result.ns_per_sample = static_cast<double>(elapsed.count()) / frames;
    GRAFITE_CHECK(host.stopped_frame_position() == frames);
    GRAFITE_CHECK(keys.stats().delivered == midi.size());
    // Initial scalar restoration also uses this queue.
    GRAFITE_CHECK(params.stats().delivered == controls.size() + d.parameter_state.size());
    GRAFITE_CHECK(test::signal_metrics(result.samples).nonfinite == 0);
    result.applied = sess::capture_applied_state(built);
    return result;
}

auto view(const Render& r, FrameCount first, FrameCount last)
{ return std::span<const Sample>(r.samples).subspan(first, last - first); }

double peak(const Render& r, FrameCount first, FrameCount last)
{ return test::signal_metrics(view(r, first, last)).peak; }

double amplitude(std::span<const Sample> x, double hz)
{
    double re = 0, im = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double w = (1 - std::cos(2 * std::numbers::pi * i / x.size())) * x[i];
        const double angle = 2 * std::numbers::pi * i * hz / sample_rate;
        re += w * std::cos(angle);
        im += w * std::sin(angle);
    }
    return 2 * std::hypot(re, im) / x.size();
}

double hz(unsigned note)
{ return 440 * std::exp2((static_cast<double>(note) - 69) / 12); }

sess::SessionDefinition sine(const Fixture& f)
{
    auto d = f.poly;
    initial(d, "osc1.waveform", 0);
    initial(d, "enable2.enabled", 0);
    initial(d, "enable3.enabled", 0);
    initial(d, "enable_noise.enabled", 0);
    initial(d, "filter.cutoff", 18000);
    initial(d, "filter.resonance", 0);
    initial(d, "contour.depth", 0);
    initial(d, "amp_env.attack", 0);
    initial(d, "amp_env.decay", 0);
    initial(d, "amp_env.sustain", 1);
    initial(d, "amp_env.release", 0.03);
    return d;
}

void contract(const Fixture& f)
{
    const auto b = f.builder();
    const auto m = b.resolve(f.mono), p = b.resolve(f.poly);
    GRAFITE_CHECK(m.parameters.size() == 55 && p.parameters.size() == 47);
    GRAFITE_CHECK(f.poly.composites.size() == 1 && f.poly.graphs.size() == 1);
    const auto& c = f.poly.composites[0];
    GRAFITE_CHECK(c.graph.modules.size() == 41 && c.polyphony->voices == 8 &&
                  c.polyphony->reserve == 2 && c.polyphony->parameter_keys == "qualified");
    GRAFITE_CHECK(p.audio_inputs.empty() && p.audio_outputs.size() == 1);
    GRAFITE_CHECK(f.poly.delayed_audio_connections.empty());
    GRAFITE_CHECK(f.poly.event_inputs.size() == 2);
    GRAFITE_CHECK((p.event_input_capabilities({"voice", "midi"}) ==
                  event::InputCapabilities{true, false}));
    GRAFITE_CHECK((p.event_input_capabilities({"voice", "parameters"}) ==
                  event::InputCapabilities{false, true}));
    std::set<std::uint32_t> ids;
    for (const auto& [address, desc] : m.parameters) {
        const auto& [graph, input, key] = address;
        if (std::find(mono_only.begin(), mono_only.end(), input) != mono_only.end())
            continue;
        const auto public_key = input == "master" ? "master_gain" : input + "." + key;
        const auto& mapped = p.parameter({graph, "parameters", public_key});
        GRAFITE_CHECK(ids.insert(mapped.id.value).second);
        GRAFITE_CHECK(mapped.unit == desc.unit && mapped.choices == desc.choices &&
                      mapped.default_value == desc.default_value && mapped.minimum == desc.minimum);
        // Pool master is deliberately 0..1, not the generic gain's 0..4.
        GRAFITE_CHECK(input == "master" ? mapped.maximum == 1 : mapped.maximum == desc.maximum);
    }
    GRAFITE_CHECK(ids.size() == p.parameters.size());
    GRAFITE_CHECK(sess::serialize_session(sess::deserialize_session(
        sess::serialize_session(f.poly), f.catalog.registry())) == sess::serialize_session(f.poly));
}

void chord_and_mix(const Fixture& f)
{
    auto d = sine(f);
    auto& poly = *d.composites[0].polyphony;
    poly.mix = "unity";
    const std::array<Midi, 3> chord{{{start, 0x90, 60, 127},
        {start, 0x90, 64, 127}, {start, 0x90, 67, 127}}};
    const auto all = render(f, d, chord);
    std::vector<Sample> sum(length, 0);
    for (const auto& note : chord) {
        const auto one = render(f, d, std::span(&note, 1));
        const auto a = amplitude(view(all, 8000, length), hz(note.first));
        const auto reference = amplitude(view(one, 8000, length), hz(note.first));
        GRAFITE_CHECK(reference > 1e-4 && std::abs(a / reference - 1) < 0.015);
        for (std::size_t i = 0; i < sum.size(); ++i) sum[i] += one.samples[i];
    }
    const auto e = test::error_metrics(all.samples, sum);
    GRAFITE_CHECK(e.max_absolute < 1e-6);
    GRAFITE_CHECK(peak(all, 0, start) == 0);
    poly.mix = "capacity";
    const auto capacity = render(f, d, chord);
    poly.mix = "root_capacity";
    const auto root = render(f, d, chord);
    for (std::size_t i = 0; i < all.samples.size(); ++i) {
        GRAFITE_CHECK(std::abs(capacity.samples[i] * 8 - all.samples[i]) < 1e-6);
        GRAFITE_CHECK(std::abs(root.samples[i] * std::sqrt(8.0) - all.samples[i]) < 1e-6);
    }
    std::cout << "poly_chord_superposition_error=" << e.max_absolute << '\n';

    // Duplicate simultaneous assignments with identical deterministic noise
    // seed are correlated, not independent streams. Make this explicit.
    auto noise = d;
    initial(noise, "enable1.enabled", 0);
    initial(noise, "enable_noise.enabled", 1);
    initial(noise, "noise_level.gain", 1);
    const std::array<Midi, 2> duplicate{{{start, 0x90, 60, 100}, {start, 0x90, 60, 100}}};
    const auto one = render(f, noise, std::span(duplicate).first(1));
    const auto two = render(f, noise, duplicate);
    GRAFITE_CHECK(peak(one, start, length) > 1e-4);
    for (std::size_t i = 0; i < one.samples.size(); ++i)
        GRAFITE_CHECK(std::abs(two.samples[i] - 2 * one.samples[i]) < 1e-6);
}

void lifecycle(const Fixture& f)
{
    auto d = sine(f);
    auto& poly = *d.composites[0].polyphony;
    poly.voices = 2;
    const std::array<Midi, 15> midi{{
        {start, 0x90, 60, 100}, {301, 0x90, 67, 100}, {901, 0xb0, 64, 127},
        {1001, 0x80, 60, 0}, {1101, 0x80, 67, 0}, {3001, 0xb0, 64, 0},
        {5001, 0x90, 60, 100}, {5101, 0x90, 64, 100}, {5201, 0x90, 67, 100},
        {5211, 0x90, 69, 100}, {5221, 0x90, 71, 100}, {8001, 0xb0, 120, 0}, {9001, 0x90, 69, 127},
        {10001, 0xe0, 127, 127}, {18001, 0xb0, 120, 0}}};
    const std::array<Control, 3> controls{{{5251, "level1.gain", 0.4},
        {7001, "filter.cutoff", 16000}, {8501, "level1.gain", 0.8}}};
    const auto a = render(f, d, midi, controls);
    const auto b = render(f, d, midi, controls, irregular);
    const auto e = test::error_metrics(a.samples, b.samples);
    GRAFITE_CHECK(e.max_absolute < 2e-6);
    GRAFITE_CHECK(peak(a, 2000, 2900) > 1e-4); // pedal retains both notes
    GRAFITE_CHECK(peak(a, 4600, 5001) == 0); // both complete after release
    GRAFITE_CHECK(peak(a, 8001, 9001) == 0 && peak(a, 18001, length) == 0);
    const auto bent = view(a, 11500, 17500);
    GRAFITE_CHECK(amplitude(bent, hz(71)) > 5 * amplitude(bent, hz(69)));
    const auto applied = [&](const char* key) {
        for (const auto& x : a.applied) if (x.parameter == key) return x.value;
        GRAFITE_CHECK(false); return -1.0;
    };
    GRAFITE_CHECK(applied("level1.gain") == 0.8 && applied("filter.cutoff") == 16000);
    std::cout << "poly_partition_max_error=" << e.max_absolute << '\n';

    // At fixed capacity, the oldest held note is stolen, and the newest
    // two remain after the bounded overlap. Check the actual spectrum.
    const std::array<Midi, 3> steal{{{start, 0x90, 60, 100},
        {start, 0x90, 64, 100}, {start + 200, 0x90, 67, 100}}};
    const auto limited = render(f, d, steal);
    const auto held = view(limited, 8000, length);
    GRAFITE_CHECK(amplitude(held, hz(60)) < 0.02 * amplitude(held, hz(64)));
    GRAFITE_CHECK(amplitude(held, hz(67)) > 1e-4);
}

void shared_replay(const Fixture& f)
{
    auto d = sine(f);
    const std::array<Midi, 4> notes{{{start, 0x90, 60, 127},
        {5001, 0x90, 67, 127}, {13001, 0xb0, 120, 0}, {14001, 0x90, 69, 127}}};
    const std::array<Control, 2> control{{{2001, "level1.gain", 0},
                                       {9001, "level1.gain", 0.5}}};
    const auto r = render(f, d, notes, control);
    GRAFITE_CHECK(peak(r, 1000, 2001) > 1e-4);
    // Both the already assigned and the newly reset voice must receive
    // the zero shared gain, then the active pair must respond together.
    GRAFITE_CHECK(peak(r, 7000, 9001) < 1e-8);
    const auto held = view(r, 10300, 13001);
    GRAFITE_CHECK(amplitude(held, hz(60)) > 1e-4 && amplitude(held, hz(67)) > 1e-4);
    GRAFITE_CHECK(peak(r, 13001, 14001) == 0);
    initial(d, "level1.gain", 0.5);
    const auto fresh = render(f, d, std::span(notes).last(1));
    const auto e = test::error_metrics(view(r, 14001, length), view(fresh, 14001, length));
    GRAFITE_CHECK(e.max_absolute < 1e-6); // CC120 preserves patch, resets voice
    initial(d, "release_mode.mode", 1);
    const std::array<Midi, 2> release{{{start, 0x90, 69, 127}, {4001, 0x80, 69, 0}}};
    const auto off = render(f, d, release);
    GRAFITE_CHECK(peak(off, 3901, 4001) > 1e-4);
    GRAFITE_CHECK(peak(off, 4241, length) == 0); // 5 ms anti-click release
}

void stress_and_persistence(const Fixture& f)
{
    for (const auto count : {2, 4, 8, 16}) {
        auto d = f.poly;
        auto& p = *d.composites[0].polyphony;
        p.voices = count;
        std::vector<Midi> chord;
        for (int i = 0; i < count; ++i)
            chord.push_back({start, 0x90, static_cast<unsigned>(48 + i * 2), 127});
        const auto normal = render(f, d, chord);
        GRAFITE_CHECK(peak(normal, start, length) > 1e-5 && peak(normal, 0, length) < 1);
        for (const auto* key : {"level1.gain", "level2.gain", "level3.gain", "noise_level.gain"})
            initial(d, key, 1);
        initial(d, "enable_noise.enabled", 1);
        initial(d, "filter.cutoff", 5000);
        initial(d, "filter.resonance", 6);
        initial(d, "filter.drive", 8);
        initial(d, "amp_env.sustain", 1);
        initial(d, "osc3_frequency.mode", 1);
        initial(d, "osc3_frequency.frequency", 640);
        initial(d, "osc3_frequency.range", 1);
        for (const auto* key : {"pitch_mod_enable1.enabled", "pitch_mod_enable2.enabled",
                                "filter_mod_enable.enabled"}) initial(d, key, 1);
        for (const auto* key : {"pitch_mod_depth1.depth", "pitch_mod_depth2.depth"}) initial(d, key, 12);
        initial(d, "filter_mod_depth.depth", 4);
        initial(d, "filter_tracking.depth", 1);
        chord.insert(chord.begin(), {0, 0xb0, 1, 127});
        p.mix = "capacity";
        const auto capacity = render(f, d, chord);
        p.mix = "root_capacity";
        const auto root = render(f, d, chord);
        p.mix = "unity";
        const auto unity = render(f, d, chord);
        const double x = peak(capacity, 0, length), y = peak(root, 0, length), z = peak(unity, 0, length);
        GRAFITE_CHECK(z > 1e-4 && std::abs(z - x * count) < 1e-5 &&
                      std::abs(z - y * std::sqrt(count)) < 1e-5);
        GRAFITE_CHECK(y < 1); // tested operating point, not an acoustic guarantee
        initial(d, "master_gain", 0.8);
        const auto loud = render(f, d, chord);
        p.mix = "root_capacity";
        const auto loud_root = render(f, d, chord);
        GRAFITE_CHECK(std::abs(peak(loud_root, 0, length) * std::sqrt(count) -
                              peak(loud, 0, length)) < 1e-5);
        GRAFITE_CHECK(peak(loud, 0, length) < 16); // explicit finite overload bound
        std::cout << "poly_voices=" << count << " default_peak=" << peak(normal, 0, length)
                  << " capacity_peak=" << x << " root_capacity_peak=" << y
                  << " unity_peak=" << z << " root_master_0.8_peak=" << peak(loud_root, 0, length)
                  << " unity_master_0.8_peak=" << peak(loud, 0, length)
                  << " stress_ns_per_sample=" << root.ns_per_sample << '\n';
    }

    auto d = f.poly;
    const auto builder = f.builder();
    auto built = builder.build(d);
    const auto id = built.resolved.parameter({"voice", "parameters", "filter.cutoff"}).id;
    GRAFITE_CHECK(built.runtime.event_queues.at("parameter_control")->submit(
        1, event::ParameterEvent::make(0, id, 1234)) == event::SubmitResult::accepted);
    std::array<ConstAudioBufferView, 0> in{};
    AudioBuffer output(1, 64);
    std::array<AudioBufferView, 1> out{output.view()};
    built.runtime.host->processor().process(in, out, 64);
    const auto state = sess::capture_applied_state(built);
    GRAFITE_CHECK(state.size() == 47);
    const auto patch = sess::deserialize_preset(sess::serialize_preset(
        sess::capture_applied_preset(built, "voice", {"poly", ""})));
    auto fresh = builder.build(sess::with_preset(d, builder, "voice", patch));
    fresh.runtime.host->processor().process(in, out, 64);
    const auto restored = sess::capture_applied_state(fresh);
    GRAFITE_CHECK(restored.size() == state.size());
    for (std::size_t i = 0; i < state.size(); ++i)
        GRAFITE_CHECK(restored[i].address() == state[i].address() &&
                      restored[i].value == state[i].value);
}
} // namespace

int main()
{
    const Fixture f;
    contract(f);
    chord_and_mix(f);
    lifecycle(f);
    shared_replay(f);
    stress_and_persistence(f);
    return 0;
}
