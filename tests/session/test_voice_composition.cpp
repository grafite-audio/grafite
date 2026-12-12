// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "../support/check.hpp"

#include <array>
#include <cmath>
#include <memory>
#include <stdexcept>

#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/preset.hpp"
#include "grafite/session/session_json.hpp"

namespace sess = grafite::session;
using namespace grafite;

namespace {

sess::SessionDefinition definition()
{
    sess::SessionDefinition d;
    d.identity = {"instrument", ""};
    d.processing = {48000, 64, 32};
    sess::GraphDefinition voice;
    voice.identity = {"voice", ""};
    for (const auto* key : {"frequency", "gate", "velocity",
                            "wheel", "bend", "sustain"})
        voice.audio_inputs.push_back({{key, ""}, 1});
    voice.audio_outputs = {{{"audio", ""}, 1}, {{"complete", ""}, 1}};
    voice.modules = {
        {{"osc", ""}, "grafite.oscillator", 1, {}},
        {{"env", ""}, "grafite.adsr", 1,
            {{"attack", 0.0}, {"decay", 0.0}, {"sustain", 1.0}, {"release", 0.0}}},
        {{"amp", ""}, "grafite.vca", 1, {}}
    };
    voice.audio_input_connections = {
        {"frequency", {"osc", "frequency"}}, {"gate", {"env", "gate"}}
    };
    voice.audio_connections = {{{"osc", "audio"}, {"amp", "audio"}},
                               {{"env", "envelope"}, {"amp", "gain"}}};
    voice.audio_output_connections = {{{"amp", "audio"}, "audio"},
                                      {{"env", "complete"}, "complete"}};
    voice.event_inputs = {{"envelope", ""}};
    voice.event_input_connections = {{"envelope", {"env", "parameters"}}};
    voice.parameter_buses = {{"envelope", {"env", "parameters"}}};
    sess::PolyphonyDefinition p;
    p.voice_interface = {std::string(sess::midi1_voice_type), {1, 0}};
    p.voices = 2;
    p.reserve = 1;
    p.channels = 1;
    p.master_gain = 0.5;
    p.steal_seconds = 0.002;
    d.composites = {{"local.synth", 1, voice, p}};

    sess::GraphDefinition main;
    main.identity = {"main", ""};
    main.modules = {{{"synth", ""}, "local.synth", 1, {}}};
    main.audio_outputs = {{{"audio", ""}, 1}};
    main.audio_output_connections = {{{"synth", "audio"}, "audio"}};
    main.event_inputs = {{"midi", ""}, {"parameters", ""}};
    main.event_input_connections = {{"midi", {"synth", "midi"}},
                                    {"parameters", {"synth", "parameters"}}};
    main.parameter_buses = {{"parameters", {"synth", "parameters"}}};
    d.graphs = {main};
    d.audio_outputs = {{{"out", ""}, {"main", "audio"}}};
    d.event_inputs = {{{"notes", ""}, {"main", "midi"}, 32},
                      {{"control", ""}, {"main", "parameters"}, 32}};
    return d;
}

template<class F> void reject(F f)
{
    bool rejected = false;
    try { f(); } catch (const std::invalid_argument&) { rejected = true; }
    GRAFITE_CHECK(rejected);
}

struct Driver {
    explicit Driver(io::AudioProcessor& inner) : inner(inner) {}
    void start() {}
    void stop() {}
    io::AudioProcessor& inner;
    AudioBuffer audio{1, 64};
    void render()
    {
        const std::array<ConstAudioBufferView, 0> in{};
        std::array<AudioBufferView, 1> out{audio.view()};
        inner.process(in, out, 64);
    }
};

void test_voice_composition()
{
    auto built = [] {
        sess::ModuleCatalog catalog;
        sess::register_builtin_provider(catalog);
        auto d = definition();
        const auto json = sess::serialize_session(d);
        d = sess::deserialize_session(json, catalog.registry());
        GRAFITE_CHECK(sess::serialize_session(d) == json);
        GRAFITE_CHECK(sess::is_midi1_voice(d.composites[0].polyphony->voice_interface));
        GRAFITE_CHECK(json.find("\"voice_interface\"") != std::string::npos);
        const auto compact = sess::serialize_session(d, sess::JsonStyle::compact);
        const auto reject_json = [&](const std::string& before,
                                     const std::string& after) {
            auto bad = compact;
            const auto pos = bad.find(before);
            GRAFITE_CHECK(pos != std::string::npos);
            bad.replace(pos, before.size(), after);
            bool rejected = false;
            try { (void)sess::deserialize_session(bad, catalog.registry()); }
            catch (const sess::SessionFormatError&) { rejected = true; }
            GRAFITE_CHECK(rejected);
        };
        const std::string voice = "\"voice_interface\":{\"type\":"
            "\"grafite.voice.midi1\",\"version\":\"1.0\"}";
        reject_json("," + voice, "");
        reject_json(voice, "\"voice_interface\":{}");
        reject_json("\"grafite.voice.midi1\"", "\"grafite.voice.other\"");
        reject_json("\"version\":\"1.0\"", "\"version\":\"1.1\"");
        const sess::SessionBuilder builder(catalog.registry(), catalog.contracts());

        // Reject unsupported IDs and versions before building even unused
        // templates. Schema 2 persists the explicit MIDI1 1.0 reference.
        const auto reject_interface = [&](sess::VoiceInterface voice) {
            auto bad = d;
            bad.composites[0].polyphony->voice_interface = voice;
            reject([&] { (void)builder.resolve(bad); });
            bool rejected = false;
            try { (void)sess::serialize_session(bad); }
            catch (const sess::SessionFormatError&) { rejected = true; }
            GRAFITE_CHECK(rejected);
            auto unused = d.composites[0];
            unused.type = "local.unused";
            unused.polyphony->voice_interface = voice;
            bad = d;
            bad.composites.push_back(std::move(unused));
            reject([&] { (void)builder.resolve(bad); });
        };
        reject_interface({"grafite.voice.mpe", {1, 0}});
        reject_interface({"", {1, 0}});
        reject_interface({std::string(sess::midi1_voice_type), {0, 0}});
        reject_interface({std::string(sess::midi1_voice_type), {1, 1}});
        reject_interface({std::string(sess::midi1_voice_type), {2, 0}});
        auto bad = d;
        bad.composites[0].graph.audio_inputs[0].channels = 2;
        reject([&] { (void)builder.resolve(bad); });
        bad = d;
        bad.composites[0].graph.audio_inputs.pop_back();
        reject([&] { (void)builder.resolve(bad); });
        bad = d;
        bad.composites[0].graph.event_outputs.push_back({"out", ""});
        reject([&] { (void)builder.resolve(bad); });
        bad = d;
        bad.composites[0].polyphony->voices = 0;
        reject([&] { (void)builder.resolve(bad); });
        bad = d;
        bad.composites[0].polyphony->reserve = 33;
        reject([&] { (void)builder.resolve(bad); });
        bad = d;
        bad.composites[0].graph.audio_outputs[1].identity.id = "wrong";
        reject([&] { (void)builder.resolve(bad); });
        bad = d;
        bad.composites[0].graph.audio_output_connections.pop_back();
        reject([&] { (void)builder.resolve(bad); });
        bad = d;
        bad.composites[0].graph.parameter_buses.clear();
        reject([&] { (void)builder.resolve(bad); });
        const sess::SessionBuilder limited(catalog.registry(), catalog.contracts(),
                                            {64, 8, 150});
        reject([&] { (void)limited.resolve(d); });
        bad = d;
        bad.composites[0].polyphony->reserve = 0;
        (void)limited.resolve(bad); // same topology, fewer physical slots
        auto result = builder.build(d);
        GRAFITE_CHECK(!catalog.registry().find("local.synth"));
        return result;
    }();

    GRAFITE_CHECK((built.resolved.event_input_capabilities({"main", "midi"})
                   == event::InputCapabilities{true, false}));
    GRAFITE_CHECK((built.resolved.event_input_capabilities({"main", "parameters"})
                   == event::InputCapabilities{false, true}));
    const auto& master = built.resolved.parameter(
        {"main", "parameters", "master_gain"});
    const auto& sustain = built.resolved.parameter(
        {"main", "parameters", "sustain"});
    GRAFITE_CHECK(master.id != sustain.id);
    auto& notes = *built.runtime.event_queues.at("notes");
    auto& ctl = *built.runtime.event_queues.at("control");
    GRAFITE_CHECK(notes.submit(4, event::MidiEvent::make(0, 0x90, 69, 127)) ==
                  event::SubmitResult::accepted);
    GRAFITE_CHECK(notes.submit(12, event::MidiEvent::make(0, 0x90, 72, 127)) ==
                  event::SubmitResult::accepted);
    GRAFITE_CHECK(ctl.submit(20, event::ParameterEvent::make(0, sustain.id, 0.5)) ==
                  event::SubmitResult::accepted);
    GRAFITE_CHECK(notes.submit(32, event::MidiEvent::make(0, 0x80, 69, 0)) ==
                  event::SubmitResult::accepted);
    GRAFITE_CHECK(notes.submit(40, event::MidiEvent::make(0, 0x80, 72, 0)) ==
                  event::SubmitResult::accepted);
    auto& host = *built.runtime.host;
    runtime::RuntimeSession<Driver> run(host,
        std::make_unique<Driver>(host.processor()));
    run.start();
    run.driver().render();
    auto audio = run.driver().audio.view();
    double energy = 0;
    for (FrameCount i = 0; i < 64; ++i) {
        GRAFITE_CHECK(std::isfinite(audio(0, i)));
        if (i < 4 || i >= 41) GRAFITE_CHECK(audio(0, i) == 0);
        else energy += std::abs(audio(0, i));
    }
    GRAFITE_CHECK(energy > 0.01);
    run.stop();
    const auto state = sess::capture_applied_state(built);
    GRAFITE_CHECK(state.size() == 5);
    bool found = false;
    for (const auto& value : state)
        if (value.parameter == "sustain") {
            GRAFITE_CHECK(value.value == 0.5);
            found = true;
        }
    GRAFITE_CHECK(found);
    auto fresh = built.resolved.composition_registry->create("local.synth");
    fresh->prepare({48000, 64, 32});
    GRAFITE_CHECK(fresh->supports_realtime_reset());
    GRAFITE_CHECK(fresh->parameter_target(EventInputIndex{1}, sustain.id) == 1.0);
}

}  // namespace

int main()
{
    test_voice_composition();
    return 0;
}
