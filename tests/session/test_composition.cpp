// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "../support/check.hpp"

#include <array>
#include <memory>
#include <stdexcept>
#include <utility>

#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/preset.hpp"
#include "grafite/session/session_json.hpp"

namespace sess = grafite::session;
using namespace grafite;

namespace {

sess::GraphDefinition graph(std::string id, std::string type,
                            ModuleConfig config = {})
{
    sess::GraphDefinition g;
    g.identity = {std::move(id), ""};
    g.modules = {{{"unit", ""}, std::move(type), 1, std::move(config)}};
    g.audio_inputs = {{{"audio", ""}, 1}};
    g.audio_outputs = {{{"audio", ""}, 1}};
    g.event_inputs = {{"parameters", ""}};
    g.audio_input_connections = {{"audio", {"unit", "audio"}}};
    g.audio_output_connections = {{{"unit", "audio"}, "audio"}};
    g.event_input_connections = {{"parameters", {"unit", "parameters"}}};
    g.parameter_buses = {{"parameters", {"unit", "parameters"}}};
    return g;
}

sess::SessionDefinition definition()
{
    sess::SessionDefinition d;
    d.identity = {"nested", ""};
    d.processing = {48000, 8, 8};
    d.composites = {
        {"local.outer", 1, graph("outer", "local.inner")},
        {"local.inner", 1, graph("inner", "grafite.gain",
                                 {{"initial_gain", 0.5}})}
    };
    d.graphs = {graph("first", "local.outer"),
                graph("second", "local.outer")};
    d.audio_inputs = {{{"first_in", ""}, {"first", "audio"}},
                      {{"second_in", ""}, {"second", "audio"}}};
    d.audio_outputs = {{{"first_out", ""}, {"first", "audio"}},
                       {{"second_out", ""}, {"second", "audio"}}};
    d.event_inputs = {{{"first_ctl", ""}, {"first", "parameters"}, 8},
                      {{"second_ctl", ""}, {"second", "parameters"}, 8}};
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
    AudioBuffer input{1, 8}, first{1, 8}, second{1, 8};
    void render()
    {
        for (FrameCount i = 0; i < 8; ++i) input.view()(0, i) = 2;
        const std::array<ConstAudioBufferView, 2> in{input.view(), input.view()};
        std::array<AudioBufferView, 2> out{first.view(), second.view()};
        inner.process(in, out, 8);
    }
};

void test_nested_composition()
{
    auto built = [] {
        sess::ModuleCatalog catalog;
        sess::register_builtin_provider(catalog);
        auto d = definition();
        const auto json = sess::serialize_session(d);
        d = sess::deserialize_session(json, catalog.registry());
        GRAFITE_CHECK(sess::serialize_session(d) == json);
        const sess::SessionBuilder builder(catalog.registry(),
                                           catalog.contracts());

        auto bad = d;
        bad.composites[1].graph.modules[0].type = "local.outer";
        reject([&] { (void)builder.resolve(bad); });
        bad = d;
        bad.composites.push_back(bad.composites.front());
        reject([&] { (void)builder.resolve(bad); });
        bad = d;
        bad.composites[0].type = "grafite.gain";
        reject([&] { (void)builder.resolve(bad); });
        bad = d;
        bad.graphs[0].modules[0].contract_version = 2;
        reject([&] { (void)builder.resolve(bad); });
        bad = d;
        bad.graphs[0].modules[0].config = {{"gain", 1.0}};
        reject([&] { (void)builder.resolve(bad); });
        const sess::SessionBuilder shallow(catalog.registry(),
                                           catalog.contracts(), {64, 1, 1000});
        reject([&] { (void)shallow.resolve(d); });
        const sess::SessionBuilder tiny(catalog.registry(),
                                        catalog.contracts(), {64, 8, 5});
        reject([&] { (void)tiny.resolve(d); });
        // Unused definitions are validated as well as instantiated ones.
        bad = d;
        auto unused = graph("unused", "grafite.gain");
        unused.modules.push_back({{"second", ""}, "grafite.gain", 1, {}});
        unused.audio_input_connections.clear();
        unused.audio_connections = {{{"unit", "audio"}, {"second", "audio"}},
                                    {{"second", "audio"}, {"unit", "audio"}}};
        bad.composites.push_back({"local.unused", 1, std::move(unused)});
        reject([&] { (void)builder.resolve(bad); });
        auto result = builder.build(d);
        GRAFITE_CHECK(!catalog.registry().find("local.inner"));
        return result;
    }();

    GRAFITE_CHECK((built.resolved.event_input_capabilities({"first", "parameters"})
                   == event::InputCapabilities{false, true}));
    const auto& parameter = built.resolved.parameter(
        {"first", "parameters", "gain"});
    GRAFITE_CHECK(built.runtime.event_queues.at("first_ctl")->submit(
        4, event::ParameterEvent::make(0, parameter.id, 0.25)) ==
        event::SubmitResult::accepted);
    auto& host = *built.runtime.host;
    runtime::RuntimeSession<Driver> run(host,
        std::make_unique<Driver>(host.processor()));
    run.start();
    run.driver().render();
    for (FrameCount i = 0; i < 8; ++i) {
        GRAFITE_CHECK(run.driver().first.view()(0, i) ==
                      (i < 4 ? 1.0F : 0.5F));
        GRAFITE_CHECK(run.driver().second.view()(0, i) == 1.0F);
    }
    run.stop();
    const auto state = sess::capture_applied_state(built);
    GRAFITE_CHECK(state.size() == 2);
    GRAFITE_CHECK(state[0].value == 0.25 && state[1].value == 0.5);
    // Construct fresh nested nodes after the original catalog is gone.
    auto fresh = built.resolved.composition_registry->create("local.outer");
    fresh->prepare({48000, 8, 8});
    GRAFITE_CHECK(fresh->supports_realtime_reset());
    GRAFITE_CHECK((fresh->event_input_capabilities(EventInputIndex{0}) ==
                   event::InputCapabilities{false, true}));
    GRAFITE_CHECK(fresh->parameter_target(EventInputIndex{0}, parameter.id)
                  == 0.5);
}

sess::GraphDefinition event_graph(std::string id, std::string type,
                                 std::string port)
{
    sess::GraphDefinition g;
    g.identity = {std::move(id), ""};
    g.modules = {{{"receiver", ""}, std::move(type), 1, {}}};
    // Deliberately unrelated to MIDI: names are not capability metadata.
    g.event_inputs = {{"control", ""}};
    g.event_input_connections = {{"control", {"receiver", std::move(port)}}};
    return g;
}

void test_nested_midi_capabilities()
{
    sess::ModuleCatalog catalog;
    sess::register_builtin_provider(catalog);
    sess::SessionDefinition d;
    d.identity = {"nested_events", ""};
    d.processing = {48000, 8, 8};
    d.composites = {
        {"local.outer", 1, event_graph("outer", "local.inner", "control")},
        {"local.inner", 1,
            event_graph("inner", "grafite.midi_note_controller", "midi")}
    };
    d.graphs = {event_graph("root", "local.outer", "control")};
    d.event_inputs = {{{"queue", ""}, {"root", "control"}, 8}};
    const sess::SessionBuilder builder(catalog.registry(), catalog.contracts());
    const auto caps = [&](const auto& definition) {
        return builder.resolve(definition).event_input_capabilities(
            {"root", "control"});
    };
    GRAFITE_CHECK((caps(d) == event::InputCapabilities{true, false}));
    auto built = builder.build(d);
    auto fresh = built.resolved.composition_registry->create("local.outer");
    fresh->prepare(d.processing);
    GRAFITE_CHECK((fresh->event_input_capabilities(EventInputIndex{0}) ==
                   event::InputCapabilities{true, false}));
    GRAFITE_CHECK((fresh->event_input_capabilities(EventInputIndex{99}) ==
                   event::InputCapabilities{}));

    // Fan-out remains MIDI-capable only while all destinations opt in.
    d.graphs[0].modules.push_back(
        {{"second", ""}, "grafite.midi_note_controller", 1, {}});
    d.graphs[0].event_input_connections.push_back(
        {"control", {"second", "midi"}});
    GRAFITE_CHECK((caps(d) == event::InputCapabilities{true, false}));
    d.graphs[0].modules[1].type = "grafite.gain";
    d.graphs[0].event_input_connections[1].destination.port = "parameters";
    GRAFITE_CHECK((caps(d) == event::InputCapabilities{}));
    d.graphs[0].event_input_connections.clear();
    GRAFITE_CHECK((caps(d) == event::InputCapabilities{}));

    // Rebuilding a composite must not silently change its contract.
    bool connected = true;
    CompositeNode changing([&] {
        auto graph = std::make_unique<Graph>();
        const auto input = graph->add_event_input("events");
        auto& midi = graph->add_node<dsp::MidiNoteController>();
        if (connected) graph->connect(input, midi, EventInputIndex{0});
        return graph;
    });
    connected = false;
    reject([&] { changing.prepare(d.processing); });
}

}  // namespace

int main()
{
    test_nested_composition();
    test_nested_midi_capabilities();
    return 0;
}
