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
#include <string>
#include <vector>

using namespace grafite;
namespace sess = grafite::session;

namespace {

constexpr FrameCount total = 8192;
constexpr FrameCount start = 137;
constexpr FrameCount kill = 7001;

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

void set_config(sess::SessionDefinition& d, const std::string& id,
                const std::string& key, double value)
{
    for (auto& m : d.graphs[0].modules)
        if (m.identity.id == id) { m.config[key] = value; return; }
    GRAFITE_CHECK(false);
}

// Reconstruct the pre-E4d.4 mixer exactly to check default equivalence.
void remove_external(sess::SessionDefinition& d)
{
    test::remove_subtractive_feedback(d);
    auto& g = d.graphs[0];
    const auto added = [](const std::string& id) {
        return id == "external_clamp" || id == "external_level" ||
            id == "enable_external" || id == "sum3external";
    };
    for (auto& link : g.audio_connections)
        if (link.destination.module == "mix" && link.destination.port == "b")
            link.source = {"sum3noise", "signal"};
    std::erase_if(g.modules, [&](const auto& m) { return added(m.identity.id); });
    std::erase_if(g.audio_connections, [&](const auto& l) {
        return added(l.source.module) || added(l.destination.module);
    });
    std::erase_if(g.event_inputs, [&](const auto& p) { return added(p.id); });
    std::erase_if(g.event_input_connections, [&](const auto& l) { return added(l.source); });
    std::erase_if(g.parameter_buses, [&](const auto& p) { return added(p.input); });
    std::erase_if(d.event_inputs, [&](const auto& q) { return added(q.input.port); });
    d.audio_inputs.clear();
    g.audio_inputs.clear();
    g.audio_input_connections.clear();
}

Sample stimulus(FrameCount n)
{
    if (n % 11 == 0) return std::numeric_limits<Sample>::quiet_NaN();
    if (n % 13 == 0) return std::numeric_limits<Sample>::infinity();
    if (n % 17 == 0) return -std::numeric_limits<Sample>::max();
    if (n % 19 == 0) return std::numeric_limits<Sample>::max();
    return static_cast<Sample>(0.5 * std::sin(
        2 * std::numbers::pi * 440 * n / 48000));
}

std::vector<Sample> render(FrameCount block, bool enabled,
    bool isolated, bool mixer, bool legacy = false, double level = 1,
    bool scheduled = false, bool clean = false)
{
    Fixture f;
    auto& d = f.definition;
    if (legacy) remove_external(d);
    else {
        set_config(d, "external_level", "initial_gain", scheduled ? 0 : level);
        set_config(d, "enable_external", "enabled", enabled && !scheduled ? 1 : 0);
    }
    if (isolated)
        for (const auto* id : {"level1", "level2", "level3"})
            set_config(d, id, "initial_gain", 0);
    if (mixer) d.graphs[0].audio_output_connections[0].source = {"mix", "signal"};
    const sess::SessionBuilder builder(f.catalog.registry(), f.catalog.contracts());
    auto built = builder.build(d);
    const auto midi = [&](FrameCount frame, unsigned status) {
        GRAFITE_CHECK(built.runtime.event_queues.at("keyboard")->submit(
            frame, event::MidiEvent::make(0, status, status == 0xb0 ? 120 : 69, 100))
            == event::SubmitResult::accepted);
    };
    midi(start, 0x90);
    midi(kill, 0xb0);
    if (scheduled) {
        const auto set = [&](const char* input, const char* key,
                             FrameCount frame, double value) {
            const auto& desc = built.resolved.parameter({"voice", input, key});
            GRAFITE_CHECK(built.runtime.event_queues.at(std::string(input) + "_control")
                ->submit(frame, event::ParameterEvent::make(0, desc.id, value))
                == event::SubmitResult::accepted);
        };
        set("external_level", "gain", 123, 1);
        set("enable_external", "enabled", 1201, 1);
        set("external_level", "gain", 3003, 0.5);
        set("enable_external", "enabled", 5001, 0);
    }
    auto& host = *built.runtime.host;
    AudioBuffer input(1, block), output(1, block);
    std::array<ConstAudioBufferView, 1> in{input.view()};
    std::array<AudioBufferView, 1> out{output.view()};
    std::vector<Sample> result;
    result.reserve(total);
    for (FrameCount n = 0; n < total;) {
        const auto frames = std::min(block, total - n);
        for (FrameCount i = 0; i < frames; ++i)
            input(0, i) = clean ? Sample{0.25} : stimulus(n + i);
        host.processor().process(legacy ? std::span<const ConstAudioBufferView>{} :
            std::span<const ConstAudioBufferView>{in}, out, frames);
        result.insert(result.end(), output.channel(0), output.channel(0) + frames);
        n += frames;
    }
    GRAFITE_CHECK(host.stopped_frame_position() == total);
    GRAFITE_CHECK(test::signal_metrics(result).nonfinite == 0);
    if (scheduled) {
        const auto preset = sess::capture_applied_preset(built, "voice", {"external", ""});
        const auto restored = sess::deserialize_preset(sess::serialize_preset(preset));
        auto target = sess::with_preset(d, builder, "voice", restored);
        auto recalled = builder.build(target);
        // Initial preset events are applied on the first valid block.
        recalled.runtime.host->processor().process(in, out, block);
        unsigned found = 0;
        for (const auto& v : sess::capture_applied_state(recalled)) {
            if (v.input == "external_level") { GRAFITE_CHECK(v.value == 0.5); ++found; }
            if (v.input == "enable_external") { GRAFITE_CHECK(v.value == 0); ++found; }
        }
        GRAFITE_CHECK(found == 2);
    }
    return result;
}

void old_preset()
{
    Fixture f;
    const sess::SessionBuilder builder(f.catalog.registry(), f.catalog.contracts());
    auto legacy = f.definition;
    remove_external(legacy);
    auto old = builder.build(legacy);
    AudioBuffer input(1, 16), output(1, 16);
    std::array<ConstAudioBufferView, 1> in{input.view()};
    std::array<AudioBufferView, 1> out{output.view()};
    old.runtime.host->processor().process({}, out, 16);
    const auto preset = sess::capture_applied_preset(old, "voice", {"old", ""});
    GRAFITE_CHECK(preset.parameters.size() == 51);
    const auto d = sess::with_preset(f.definition, builder, "voice", preset);
    auto current = builder.build(d);
    current.runtime.host->processor().process(in, out, 16);
    unsigned found = 0;
    for (const auto& v : sess::capture_applied_state(current))
        if (v.input == "external_level" || v.input == "enable_external") {
            GRAFITE_CHECK(v.value == 0);
            ++found;
        }
    GRAFITE_CHECK(found == 2);
}

} // namespace

int main()
{
    old_preset();
    const auto previous = render(512, false, false, false, true);
    GRAFITE_CHECK(previous == render(512, false, false, false));
    GRAFITE_CHECK(previous == render(512, false, false, false, false, 0));
    GRAFITE_CHECK(previous == render(127, false, false, false));
    const auto mix = render(512, true, true, true);
    GRAFITE_CHECK(mix == render(127, true, true, true));
    const auto half = render(512, true, true, true, false, 0.5);
    for (FrameCount n = 0; n < total; ++n) {
        const auto x = stimulus(n);
        const auto clamped = std::isfinite(x) ? std::clamp(x, -1.0F, 1.0F) : 0.0F;
        GRAFITE_CHECK_NEAR(mix[n], clamped / 12.0, 1e-8);
        GRAFITE_CHECK_NEAR(half[n], mix[n] * 0.5, 1e-8);
    }
    const auto changed = render(512, true, true, true, false, 1, true, true);
    GRAFITE_CHECK(changed == render(127, true, true, true, false, 1, true, true));
    GRAFITE_CHECK(changed[1200] == 0);
    GRAFITE_CHECK_NEAR(changed[1440], 0.25 / 12, 1e-8);
    GRAFITE_CHECK_NEAR(changed[3962], 0.125 / 12, 1e-8);
    GRAFITE_CHECK(changed[5240] == 0);
    const auto audio = render(512, true, true, false);
    GRAFITE_CHECK(audio == render(127, true, true, false));
    const auto active = test::signal_metrics(
        std::span<const Sample>(audio).subspan(2048, 4096));
    GRAFITE_CHECK(active.rms > 1e-5 && active.peak < 0.6);
    GRAFITE_CHECK(std::all_of(audio.begin(), audio.begin() + start,
                              [](auto x) { return x == 0; }));
    GRAFITE_CHECK(std::all_of(audio.begin() + kill, audio.end(),
                              [](auto x) { return x == 0; }));
    std::cout << "external_mixer_peak=" << test::signal_metrics(mix).peak
              << "\nexternal_output_peak=" << active.peak
              << "\nexternal_output_rms=" << active.rms << '\n';
}
