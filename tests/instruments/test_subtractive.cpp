// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "grafite/io/output_channel_router.hpp"
#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/preset.hpp"
#include "grafite/session/preset_file.hpp"
#include "grafite/session/session_file.hpp"
#include "../../examples/instruments/subtractive/preset_migration.hpp"

namespace sess = grafite::session;
using namespace grafite;

namespace {

constexpr FrameCount total = 4096;
constexpr FrameCount note_on = 17;
constexpr FrameCount note_off = 2000;
constexpr FrameCount kill = 3001;

struct Driver {
    Driver(io::AudioProcessor& inner, FrameCount block, ChannelCount channels)
        : inner(inner), block(block), audio(channels, block), input(1, block) {}
    void start() {}
    void stop() {}
    io::AudioProcessor& inner;
    FrameCount block;
    AudioBuffer audio, input;
    void render()
    {
        const std::array<ConstAudioBufferView, 1> in{input.view()};
        std::array<AudioBufferView, 1> out{audio.view()};
        inner.process(in, out, block);
    }
};

void restore_svf(sess::SessionDefinition& d)
{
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

std::vector<Sample> render(FrameCount block, unsigned isolated = 0,
                           bool change = false, bool stereo = false,
                           bool legacy = false, unsigned wave = 0,
                           bool sources = false, bool svf = false)
{
    sess::ModuleCatalog catalog;
    sess::register_builtin_provider(catalog);
    auto d = sess::load_session(
        "examples/instruments/subtractive/subtractive.session.json",
        catalog.registry());
    if (legacy || svf) restore_svf(d);
    for (auto& m : d.graphs.at(0).modules) {
        for (unsigned i = 1; i <= 3; ++i) {
            if (isolated && isolated != i &&
                m.identity.id == "level" + std::to_string(i))
                m.config["initial_gain"] = 0.0;
        }
    }

    if (legacy) {
        auto& g = d.graphs.at(0);
        // Remove the E4d.2 additions to reconstruct the original mixer.
        const auto added = [](const std::string& id) {
            return id == "noise" || id == "noise_level" || id == "enable_noise" ||
                   id == "enable1" || id == "enable2" || id == "enable3" ||
                   id == "sum3noise" || id == "osc3_frequency" ||
                   id == "mod_mix" || id == "mod_wheel" ||
                   id == "pitch_mod1" || id == "pitch_mod2" ||
                   id == "pitch_mod_depth1" || id == "pitch_mod_depth2" ||
                   id == "pitch_mod_enable1" || id == "pitch_mod_enable2" ||
                   id == "filter_mod_depth" || id == "filter_mod_enable" ||
                   id == "filter_tracking" || id == "cutoff_octaves" ||
                   id == "release_mode";
        };
        std::erase_if(g.modules, [&](const auto& m) { return added(m.identity.id); });
        for (auto& link : g.audio_connections) {
            if (link.source.module == "enable1") link.source = {"level1", "audio"};
            if (link.source.module == "enable2") link.source = {"level2", "audio"};
            if (link.source.module == "sum3noise") link.source = {"level3", "audio"};
            if (link.source.module == "osc3_frequency") link.source = {"master_pitch", "frequency"};
            if (link.source.module == "pitch_mod1") link.source = {"pitch1", "frequency"};
            if (link.source.module == "pitch_mod2") link.source = {"pitch2", "frequency"};
        }
        std::erase_if(g.audio_connections, [&](const auto& link) {
            return added(link.source.module) || added(link.destination.module);
        });
        std::erase_if(g.event_inputs, [&](const auto& x) { return added(x.id); });
        std::erase_if(g.event_input_connections, [&](const auto& x) {
            return added(x.source);
        });
        std::erase_if(g.parameter_buses, [&](const auto& x) { return added(x.input); });
        std::erase_if(d.event_inputs, [&](const auto& x) { return added(x.input.port); });
        for (auto& m : g.modules) {
            if (m.type == "grafite.modulated_svf") m.type = "grafite.svf";
            if (m.type == "grafite.dynamic_oscillator") m.type = "grafite.oscillator";
            if (m.type == "grafite.switchable_adsr") m.type = "grafite.adsr";
            if (m.type == "grafite.retrigger_midi_note_controller")
                m.type = "grafite.midi_note_controller";
        }
        const auto is_pitch = [](const std::string& id) {
            return id == "master_pitch" || id == "pitch1" ||
                   id == "pitch2" || id == "pitch3";
        };
        const auto is_wave = [&](const std::string& id) {
            return id == "osc1" || id == "osc2" || id == "osc3" ||
                   id == "articulation" || is_pitch(id);
        };
        std::erase_if(g.modules, [&](const auto& m) { return is_pitch(m.identity.id); });
        std::erase_if(g.audio_connections, [&](const auto& x) {
            return is_pitch(x.destination.module) ||
                   (x.source.module == "notes" && x.source.port == "retrigger");
        });
        for (auto& x : g.audio_connections) {
            if (x.source.module == "master_pitch") x.source = {"notes", "frequency"};
            else if (is_pitch(x.source.module))
                x.source = {"tune" + x.source.module.substr(5), "audio"};
        }
        std::erase_if(g.parameters, [&](const auto& x) { return is_pitch(x.input); });
        std::erase_if(g.event_inputs, [&](const auto& x) { return is_wave(x.id); });
        std::erase_if(g.event_input_connections, [&](const auto& x) {
            return is_wave(x.source);
        });
        std::erase_if(g.parameter_buses, [&](const auto& x) { return is_wave(x.input); });
        std::erase_if(d.event_inputs, [&](const auto& x) {
            return is_wave(x.input.port);
        });
    }
    const sess::SessionBuilder builder(catalog.registry(), catalog.contracts());
    auto built = builder.build(d);
    GRAFITE_CHECK(built.resolved.event_input_capabilities({"voice", "midi"})
                  == event::InputCapabilities{true, false});
    auto& notes = *built.runtime.event_queues.at("keyboard");
    GRAFITE_CHECK(notes.submit(note_on, event::MidiEvent::make(0, 0x90, 69, 100))
                  == event::SubmitResult::accepted);
    if (sources)
        GRAFITE_CHECK(notes.submit(1024, event::MidiEvent::make(0, 0xb0, 1, 127))
                      == event::SubmitResult::accepted);
    GRAFITE_CHECK(notes.submit(note_off, event::MidiEvent::make(0, 0x80, 69, 0))
                  == event::SubmitResult::accepted);
    GRAFITE_CHECK(notes.submit(kill, event::MidiEvent::make(0, 0xb0, 120, 0))
                  == event::SubmitResult::accepted);
    const auto& level = built.resolved.parameter({"voice", "level2", "gain"});
    if (change) {
        GRAFITE_CHECK(built.runtime.event_queues.at("level2_control")->submit(
            1024, event::ParameterEvent::make(0, level.id, 0.0))
            == event::SubmitResult::accepted);
    }
    if (wave) {
        const auto input = "osc" + std::to_string(wave);
        const auto& desc = built.resolved.parameter({"voice", input, "waveform"});
        GRAFITE_CHECK(desc.choices.size() == 8);
        GRAFITE_CHECK(built.runtime.event_queues.at(input + "_control")->submit(
            1024, event::ParameterEvent::make(0, desc.id, 0))
            == event::SubmitResult::accepted);
    }
    if (sources) {
        const auto set = [&](const std::string& input, const std::string& key,
                             FrameCount frame, double value) {
            const auto& desc = built.resolved.parameter({"voice", input, key});
            GRAFITE_CHECK(built.runtime.event_queues.at(input + "_control")->submit(
                frame, event::ParameterEvent::make(0, desc.id, value))
                == event::SubmitResult::accepted);
        };
        set("enable2", "enabled", 1024, 0);
        set("enable_noise", "enabled", 1024, 1);
        set("noise", "color", 1500, 1);
        set("level2", "gain", 1600, 0.9);
        set("enable2", "enabled", 1800, 1);
        set("osc3_frequency", "frequency", 2000, 640);
        set("osc3_frequency", "mode", 2200, 1);
        set("osc3_frequency", "range", 2400, 1);
        set("mod_mix", "mix", 1200, 0.25);
        set("pitch_mod_depth1", "depth", 1200, 7.5);
        set("pitch_mod_enable1", "enabled", 1200, 1);
        set("pitch_mod_depth2", "depth", 1600, 3.5);
        set("pitch_mod_enable2", "enabled", 1600, 1);
        set("filter_mod_depth", "depth", 1800, 1.5);
        set("filter_mod_enable", "enabled", 1800, 1);
        set("filter_tracking", "depth", 1800, 0.5);
        set("filter", "resonance", 1800, 3.0);
        set("filter", "drive", 1800, 2.0);
        set("release_mode", "mode", 1800, 2.0);
    }
    auto& host = *built.runtime.host;
    io::OutputChannelRouter router(host.processor(), 1, block,
                                   io::ChannelRouting({0, 0}));
    io::AudioProcessor& processor = stereo ?
        static_cast<io::AudioProcessor&>(router) : host.processor();
    runtime::RuntimeSession<Driver> run(
        host, std::make_unique<Driver>(processor, block, stereo ? 2 : 1));
    std::vector<Sample> result;
    result.reserve(total);
    run.start();
    for (FrameCount n = 0; n < total; n += block) {
        run.driver().render();
        const auto audio = run.driver().audio.view();
        for (FrameCount i = 0; i < block; ++i) {
            if (stereo) GRAFITE_CHECK(audio(0, i) == audio(1, i));
            result.push_back(audio(0, i));
        }
    }
    run.stop();
    GRAFITE_CHECK(host.stopped_frame_position() == total);
    GRAFITE_CHECK(router.invalid_blocks() == 0);
    if (change) {
        bool found = false;
        for (const auto& value : sess::capture_applied_state(built)) {
            if (value.graph == "voice" && value.input == "level2" &&
                value.parameter == "gain") {
                GRAFITE_CHECK(value.value == 0.0);
                found = true;
            }
        }
        GRAFITE_CHECK(found);
    }
    if (sources) {
        const auto preset = sess::capture_applied_preset(built, "voice", {"sources", ""});
        GRAFITE_CHECK(preset.parameters.size() == 53);
        const auto restored = sess::deserialize_preset(sess::serialize_preset(preset));
        const auto recalled = sess::with_preset(d, builder, "voice", restored);
        auto fresh = builder.build(recalled);
        auto& fresh_host = *fresh.runtime.host;
        runtime::RuntimeSession<Driver> recall(fresh_host,
            std::make_unique<Driver>(fresh_host.processor(), block, 1));
        recall.start();
        recall.driver().render();
        recall.stop();
        unsigned found = 0;
        for (const auto& value : sess::capture_applied_state(fresh)) {
            if (value.input == "mod_mix" || value.input == "pitch_mod_depth1" ||
                value.input == "pitch_mod_depth2" ||
                value.input == "pitch_mod_enable1" || value.input == "pitch_mod_enable2") {
                const double expected = value.input == "mod_mix" ? 0.25 :
                    value.input == "pitch_mod_depth1" ? 7.5 :
                    value.input == "pitch_mod_depth2" ? 3.5 : 1;
                GRAFITE_CHECK(value.value == expected);
                ++found;
            }
            if (value.input == "filter_mod_depth" || value.input == "filter_mod_enable" ||
                value.input == "filter_tracking") {
                GRAFITE_CHECK(value.value == (value.input == "filter_mod_depth" ? 1.5 :
                    value.input == "filter_tracking" ? 0.5 : 1));
                ++found;
            }
            if (value.input == "release_mode") {
                GRAFITE_CHECK(value.value == 2);
                ++found;
            }
            if (value.input == "filter" && value.parameter != "cutoff") {
                GRAFITE_CHECK(value.value == (value.parameter == "resonance" ? 3 : 2));
                ++found;
            }
            if (value.input == "osc3_frequency") {
                GRAFITE_CHECK(value.value == (value.parameter == "frequency" ? 640 : 1));
                ++found;
            }
            if (value.input == "enable2" || value.input == "enable_noise" ||
                value.input == "noise" || value.input == "level2") {
                GRAFITE_CHECK(value.value == (value.input == "level2" ? 0.9 : 1));
                ++found;
            }
        }
        GRAFITE_CHECK(found == 18);
    }
    if (wave) {
        const auto input = "osc" + std::to_string(wave);
        unsigned found = 0;
        for (const auto& value : sess::capture_applied_state(built)) {
            if (value.parameter != "waveform") continue;
            const double expected = value.input == input ? 0 :
                value.input == "osc3" ? 3 : 2;
            GRAFITE_CHECK(value.value == expected);
            ++found;
        }
        GRAFITE_CHECK(found == 3);
        const auto preset = sess::capture_applied_preset(built, "voice",
                                                        {"wave_test", ""});
        GRAFITE_CHECK(preset.parameters.size() == 53);
        const auto restored = sess::deserialize_preset(sess::serialize_preset(preset));
        const auto recalled = sess::with_preset(d, builder, "voice", restored);
        auto fresh = builder.build(recalled);
        auto& fresh_host = *fresh.runtime.host;
        runtime::RuntimeSession<Driver> recall(fresh_host,
            std::make_unique<Driver>(fresh_host.processor(), block, 1));
        recall.start();
        recall.driver().render();
        recall.stop();
        unsigned recalled_waves = 0;
        for (const auto& value : sess::capture_applied_state(fresh)) {
            if (value.parameter != "waveform") continue;
            const double expected = value.input == input ? 0 :
                value.input == "osc3" ? 3 : 2;
            GRAFITE_CHECK(value.value == expected);
            ++recalled_waves;
        }
        GRAFITE_CHECK(recalled_waves == 3);
    }
    return result;
}

void check_filter_preset_contract()
{
    sess::ModuleCatalog catalog;
    sess::register_builtin_provider(catalog);
    const auto current = sess::load_session(
        "examples/instruments/subtractive/subtractive.session.json",
        catalog.registry());
    const sess::SessionBuilder builder(catalog.registry(), catalog.contracts());

    // The historical SVF receivers remain available. Neither Q nor
    // raw feedback can be reinterpreted by generic preset validation.
    auto previous = current;
    restore_svf(previous);
    auto& old_graph = previous.graphs.at(0);
    for (auto& m : old_graph.modules)
        if (m.type == "grafite.switchable_adsr") m.type = "grafite.retrigger_adsr";
    std::erase_if(old_graph.audio_connections, [](const auto& link) {
        return link.destination.port == "release_mode";
    });
    auto earlier = previous;
    auto& graph = earlier.graphs.at(0);
    for (auto& m : graph.modules)
        if (m.identity.id == "filter") m.type = "grafite.svf";
    std::erase_if(graph.audio_connections, [](const auto& link) {
        return link.destination.module == "filter" &&
               link.destination.port == "cutoff_octaves";
    });
    const auto preset = sess::make_preset(builder.resolve(earlier), "voice",
        {"earlier_filter", ""}, {
            {"voice", "filter", "cutoff", 800},
            {"voice", "filter", "q", 1.25},
            {"voice", "amp_env", "release", 0.3},
            {"voice", "filter_env", "decay", 0.4},
            {"voice", "level2", "gain", 0.4}
        });
    (void)builder.build(sess::with_preset(earlier, builder, "voice", preset));

    auto svf_preset = preset;
    for (auto& value : svf_preset.parameters)
        if (value.input == "filter") value.type = "grafite.modulated_svf";
    (void)builder.build(sess::with_preset(previous, builder, "voice", svf_preset));
    for (const auto& old : {preset, svf_preset}) {
        bool rejected = false;
        try {
            (void)sess::with_preset(current, builder, "voice", old);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        GRAFITE_CHECK(rejected);
    }

    // Exercise the same application-only migration used by the CLI.
    namespace app = grafite::example::subtractive;
    const auto original_text = sess::serialize_preset(svf_preset);
    const auto migrated = app::migrate_preset(svf_preset, current, builder,
        app::LadderMigration{100.0 / 3, 1.5});
    GRAFITE_CHECK(sess::serialize_preset(svf_preset) == original_text);
    GRAFITE_CHECK(migrated.parameters.size() == 7);
    const auto rejected = [&](const auto& old, auto settings) {
        try {
            (void)app::migrate_preset(old, current, builder, settings);
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    GRAFITE_CHECK(rejected(svf_preset, std::optional<app::LadderMigration>{}));
    GRAFITE_CHECK(rejected(svf_preset, app::LadderMigration{101, 1}));
    auto q_only = svf_preset;
    std::erase_if(q_only.parameters, [](const auto& v) {
        return v.input != "filter" || v.parameter != "q";
    });
    const auto migrated_q = app::migrate_preset(q_only, current, builder,
        app::LadderMigration{25, 1});
    GRAFITE_CHECK(migrated_q.parameters.size() == 2);
    bool wrong_target = false;
    try {
        (void)app::migrate_preset(q_only, previous, builder,
            app::LadderMigration{25, 1});
    } catch (const std::invalid_argument&) {
        wrong_target = true;
    }
    GRAFITE_CHECK(wrong_target);
    auto wrong = svf_preset;
    for (auto& v : wrong.parameters)
        if (v.parameter == "q") v.unit = "Hz";
    GRAFITE_CHECK(rejected(wrong, app::LadderMigration{25, 1}));
    auto envelope_only = svf_preset;
    std::erase_if(envelope_only.parameters, [](const auto& v) {
        return v.input == "filter";
    });
    const auto migrated_envelope = app::migrate_preset(envelope_only, current, builder);
    GRAFITE_CHECK(migrated_envelope.parameters.size() == 4);
    GRAFITE_CHECK(rejected(envelope_only, app::LadderMigration{25, 1}));
    GRAFITE_CHECK(sess::serialize_preset(app::migrate_preset(migrated, current, builder))
                  == sess::serialize_preset(migrated));

    const auto candidate = sess::with_preset(current, builder, "voice", migrated);
    auto built = builder.build(candidate);
    auto& host = *built.runtime.host;
    runtime::RuntimeSession<Driver> run(host,
        std::make_unique<Driver>(host.processor(), 64, 1));
    run.start();
    run.driver().render();
    run.stop();
    unsigned found = 0;
    for (const auto& value : sess::capture_applied_state(built)) {
        if (value.input == "filter") {
            GRAFITE_CHECK_NEAR(value.value, (value.parameter == "cutoff" ? 800 :
                value.parameter == "resonance" ? 2 : 1.5), 1e-12);
            ++found;
        }
        if (value.input == "amp_env" && value.parameter == "release") {
            GRAFITE_CHECK(value.value == 0.3);
            ++found;
        }
        if (value.input == "filter_env" && value.parameter == "decay") {
            GRAFITE_CHECK(value.value == 0.4);
            ++found;
        }
        if (value.input == "level2") {
            GRAFITE_CHECK(value.value == 0.4);
            ++found;
        }
        if (value.input == "release_mode") {
            GRAFITE_CHECK(value.value == 0);
            ++found;
        }
        if (value.input == "filter_tracking" || value.input == "filter_mod_enable")
            GRAFITE_CHECK(value.value == 0);
    }
    GRAFITE_CHECK(found == 7);
}

void check_instrument()
{
    const auto mix = render(512);
    const auto svf_mix = render(512, 0, false, false, false, 0, false, true);
    GRAFITE_CHECK(svf_mix == render(512, 0, false, false, true));
    GRAFITE_CHECK(mix != svf_mix);
    // Retain the previous linear superposition check on the explicit
    // SVF reference. It is not a property of the nonlinear ladder.
    const auto svf1 = render(512, 1, false, false, false, 0, false, true);
    const auto svf2 = render(512, 2, false, false, false, 0, false, true);
    const auto svf3 = render(512, 3, false, false, false, 0, false, true);
    for (FrameCount n = 0; n < total; ++n)
        GRAFITE_CHECK_NEAR(svf_mix[n],
            static_cast<double>(svf1[n]) + svf2[n] + svf3[n], 1e-6);
    for (unsigned i = 1; i <= 3; ++i) {
        const auto baseline = render(512, i);
        const auto changed_wave = render(512, i, false, false, false, i);
        GRAFITE_CHECK(changed_wave == render(64, i, false, false, false, i));
        double difference = 0;
        for (FrameCount n = 0; n < total; ++n) {
            GRAFITE_CHECK(std::isfinite(changed_wave[n]));
            if (n < 1024) GRAFITE_CHECK(changed_wave[n] == baseline[n]);
            if (n >= kill) GRAFITE_CHECK(changed_wave[n] == 0);
            if (n >= 1024) difference += std::abs(changed_wave[n] - baseline[n]);
        }
        GRAFITE_CHECK(difference > 0.001);
    }
    const auto sources = render(512, 0, false, false, false, 0, true);
    GRAFITE_CHECK(sources == render(64, 0, false, false, false, 0, true));
    double source_difference = 0;
    for (FrameCount n = 0; n < total; ++n) {
        if (n < 1024) GRAFITE_CHECK(sources[n] == mix[n]);
        if (n >= kill) GRAFITE_CHECK(sources[n] == 0);
        GRAFITE_CHECK(std::isfinite(sources[n]) && std::abs(sources[n]) < 0.2);
        source_difference += std::abs(sources[n] - mix[n]);
    }
    GRAFITE_CHECK(source_difference > 0.001);
    const auto small = render(64);
    const auto a = render(512, 1);
    const auto b = render(512, 2);
    const auto c = render(512, 3);
    const auto changed = render(512, 0, true);
    GRAFITE_CHECK(render(512, 0, true, true) == changed);
    GRAFITE_CHECK(render(64, 0, false, true) == small);
    std::array<double, 3> energy{};
    double difference = 0;
    for (FrameCount n = 0; n < total; ++n) {
        GRAFITE_CHECK(std::isfinite(mix[n]));
        GRAFITE_CHECK(std::abs(mix[n]) < 0.2);
        GRAFITE_CHECK_NEAR(mix[n], small[n], 1e-6);
        // Each isolated oscillator must produce finite audio; their
        // sum is intentionally not an exact nonlinear-filter reference.
        GRAFITE_CHECK(std::isfinite(a[n]) && std::isfinite(b[n]) &&
                      std::isfinite(c[n]));
        if (n < note_on || n >= kill) {
            GRAFITE_CHECK(mix[n] == 0);
            GRAFITE_CHECK(changed[n] == 0);
        }
        if (n < 1024)
            GRAFITE_CHECK_NEAR(mix[n], changed[n], 1e-7);
        else
            difference += std::abs(mix[n] - changed[n]);
        energy[0] += std::abs(a[n]);
        energy[1] += std::abs(b[n]);
        energy[2] += std::abs(c[n]);
    }
    for (double value : energy)
        GRAFITE_CHECK(value > 0.001);
    GRAFITE_CHECK(difference > 0.001);
}

} // namespace

int main()
{
    check_filter_preset_contract();
    check_instrument();
    return 0;
}
