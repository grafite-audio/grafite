// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "../support/check.hpp"

#include <algorithm>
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

// A voice may expose identical receiver-local keys on independent buses.
// Qualified names are explicit, not dependent on conflicts or input order.
void test_qualified_parameters()
{
    sess::ModuleCatalog catalog;
    sess::register_builtin_provider(catalog);
    const sess::SessionBuilder builder(catalog.registry(), catalog.contracts());
    auto d = definition();
    GRAFITE_CHECK(sess::serialize_session(d).find("parameter_keys") ==
                  std::string::npos);
    auto& c = d.composites[0];
    auto& g = c.graph;
    for (const auto* name : {"first", "second"}) {
        g.modules.push_back({{name, ""}, "grafite.gain", 1,
                             {{"initial_gain", 1.0}}});
        g.event_inputs.push_back({name, ""});
        g.event_input_connections.push_back({name, {name, "parameters"}});
        g.parameter_buses.push_back({name, {name, "parameters"}});
    }
    g.audio_connections[0] = {{"osc", "audio"}, {"first", "audio"}};
    g.audio_connections.push_back({{"first", "audio"}, {"second", "audio"}});
    g.audio_connections.push_back({{"second", "audio"}, {"amp", "audio"}});
    reject([&] { (void)builder.resolve(d); }); // legacy keys still reject
    c.polyphony->parameter_keys = "local";
    reject([&] { (void)builder.resolve(d); });
    c.polyphony->parameter_keys = "unknown";
    reject([&] { (void)builder.resolve(d); });
    bool bad_codec = false;
    try { (void)sess::serialize_session(d); }
    catch (const sess::SessionFormatError&) { bad_codec = true; }
    GRAFITE_CHECK(bad_codec);
    c.polyphony->parameter_keys = "qualified";
    const auto json = sess::serialize_session(d);
    const auto roundtrip = sess::deserialize_session(json, catalog.registry());
    GRAFITE_CHECK(sess::serialize_session(roundtrip) == json);
    GRAFITE_CHECK(roundtrip.composites[0].polyphony->parameter_keys == "qualified");
    auto invalid_json = json;
    const auto mode = invalid_json.find("\"qualified\"");
    GRAFITE_CHECK(mode != std::string::npos);
    invalid_json.replace(mode, std::string("\"qualified\"").size(), "\"unknown\"");
    bad_codec = false;
    try { (void)sess::deserialize_session(invalid_json, catalog.registry()); }
    catch (const sess::SessionFormatError&) { bad_codec = true; }
    GRAFITE_CHECK(bad_codec);
    const auto resolved = builder.resolve(roundtrip);
    const auto& first = resolved.parameter({"main", "parameters", "first.gain"});
    const auto& second = resolved.parameter({"main", "parameters", "second.gain"});
    GRAFITE_CHECK(first.id != second.id && first.default_value == 1 &&
                  second.default_value == 1);
    GRAFITE_CHECK(resolved.parameter({"main", "parameters", "envelope.sustain"})
                  .default_value == 1);
    GRAFITE_CHECK(resolved.parameter({"main", "parameters", "master_gain"})
                  .id.value == 1);
    GRAFITE_CHECK(resolved.parameters.size() == 7);
    reject([&] { (void)resolved.parameter({"main", "parameters", "gain"}); });

    // Persist by public key, then reorder the child buses. IDs may change
    // but names and targets must continue to refer to the same receivers.
    d.parameter_state = {{"main", "parameters", "first.gain", 0.25},
                         {"main", "parameters", "second.gain", 0.5}};
    std::reverse(g.event_inputs.begin(), g.event_inputs.end());
    auto built = builder.build(d);
    auto& host = *built.runtime.host;
    AudioBuffer output(1, 64);
    const std::array<ConstAudioBufferView, 0> in{};
    std::array<AudioBufferView, 1> out{output.view()};
    host.processor().process(in, out, 64);
    const auto state = sess::capture_applied_state(built);
    for (const auto& value : d.parameter_state) {
        const auto it = std::find_if(state.begin(), state.end(), [&](const auto& current) {
            return current.address() == value.address();
        });
        GRAFITE_CHECK(it != state.end() && it->value == value.value);
    }

    // Reject an overlong generated address rather than truncating it.
    auto bad = d;
    auto& voice = bad.composites[0].graph;
    const std::string long_name(128, 'a');
    for (auto& input : voice.event_inputs)
        if (input.id == "first") input.id = long_name;
    for (auto& link : voice.event_input_connections)
        if (link.source == "first") link.source = long_name;
    for (auto& bus : voice.parameter_buses)
        if (bus.input == "first") bus.input = long_name;
    bad.parameter_state.clear();
    reject([&] { (void)builder.resolve(bad); });

    // Dotted components can occur in their own right (e.g. nested voices).
    // Distinct pairs producing the same public key must reject explicitly.
    auto ambiguous = definition();
    auto nested = ambiguous.composites[0];
    nested.type = "local.nested";
    nested.polyphony->parameter_keys = "qualified";
    auto& outer = ambiguous.composites[0];
    outer.polyphony->parameter_keys = "qualified";
    auto& recipe = outer.graph;
    recipe.modules.push_back({{"nested", ""}, "local.nested", 1, {}});
    recipe.modules.push_back({{"extra", ""}, "grafite.adsr", 1, {}});
    recipe.event_inputs.push_back({"prefix", ""});
    recipe.event_inputs.push_back({"prefix.envelope", ""});
    recipe.event_input_connections.push_back({"prefix", {"nested", "parameters"}});
    recipe.event_input_connections.push_back({"prefix.envelope", {"extra", "parameters"}});
    recipe.parameter_buses.push_back({"prefix", {"nested", "parameters"}});
    recipe.parameter_buses.push_back({"prefix.envelope", {"extra", "parameters"}});
    ambiguous.composites.push_back(std::move(nested));
    bool collision = false;
    try { (void)builder.resolve(ambiguous); }
    catch (const std::invalid_argument& error) {
        collision = std::string(error.what()).find("Duplicate voice parameter key: prefix.envelope.")
                    != std::string::npos;
    }
    GRAFITE_CHECK(collision);
}

}  // namespace

int main()
{
    test_voice_composition();
    test_qualified_parameters();
    return 0;
}
