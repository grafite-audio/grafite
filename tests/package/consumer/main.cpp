// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <grafite/core/graph.hpp>
#include <grafite/core/engine.hpp>
#include <grafite/dsp/gain.hpp>
#include <grafite/event/parameter_event.hpp>
#include <grafite/runtime/runtime_definition.hpp>
#include <grafite/io/file_audio_backend.hpp>
#include <grafite/session/builtin_catalog.hpp>
#include <grafite/session/session_definition.hpp>
#include <grafite/session/session_json.hpp>
#include <grafite/session/preset_json.hpp>

#include <iostream>
#include <utility>

int main()
{
    using namespace grafite;
    Graph graph;
    const auto input = graph.add_audio_input("Input", 1);
    const auto output = graph.add_audio_output("Output", 1);
    const auto control = graph.add_event_input("Gain");
    auto& gain = graph.add_node<dsp::GainNode>(1, 0.5);
    graph.connect(input, gain, AudioInputIndex{0});
    graph.connect(gain, AudioOutputIndex{0}, output);
    graph.connect(control, gain, EventInputIndex{0});

    Engine engine(std::move(graph).compile({48000, 8, 8}));
    auto in = engine.audio_input_buffer(input);
    const auto out = engine.audio_output_buffer(output);
    auto events = engine.event_input_buffer(control);
    for (FrameCount i = 0; i < 4; ++i) in(0, i) = 2;
    if (!events.push(event::ParameterEvent::make(
            2, dsp::GainNode::gain_id, 0.25))) return 1;
    engine.process(4);
    if (engine.frame_position() != 4 ||
        out(0, 0) != 1 || out(0, 1) != 1 ||
        out(0, 2) != 0.5F || out(0, 3) != 0.5F) return 1;
    session::ModuleCatalog catalog;
    session::register_builtin_provider(catalog);
    catalog.register_provider({"consumer", 1}, {
        {{"consumer.gain", "External gain", {{"initial_gain", 0.5, {}}}},
         [](const ModuleConfig& config) {
             return std::make_unique<dsp::GainNode>(
                 1, std::get<double>(config.at("initial_gain")));
         },
         {"consumer.gain", 1, {"audio"}, {"audio"}, {"parameters"}, {}}}
    });
    const auto& registry = catalog.registry();
    const auto& contracts = catalog.contracts();
    if (!catalog.provider_for("consumer.gain")) return 1;
    session::SessionDefinition definition;
    definition.identity = {"portable_session", "Portable session"};
    definition.processing = {48000, 8, 8};
    session::GraphDefinition persistent;
    persistent.identity = {"gain_graph", ""};
    persistent.modules = {
        {{"gain", ""}, "consumer.gain", 1, {{"initial_gain", 0.5}}}
    };
    persistent.audio_inputs = {{{"in", ""}, 1}};
    persistent.audio_outputs = {{{"out", ""}, 1}};
    persistent.event_inputs = {{"params", ""}};
    persistent.audio_input_connections = {{"in", {"gain", "audio"}}};
    persistent.audio_output_connections = {{{"gain", "audio"}, "out"}};
    persistent.event_input_connections = {{"params", {"gain", "parameters"}}};
    persistent.parameters = {{"params", {"gain", "parameters"}, "gain"}};
    definition.graphs.push_back(persistent);
    definition.audio_inputs = {{{"input", ""}, {"gain_graph", "in"}}};
    definition.audio_outputs = {{{"output", ""}, {"gain_graph", "out"}}};
    definition.event_inputs = {{{"control", ""}, {"gain_graph", "params"}, 8}};
    const auto restored = session::deserialize_session(
        session::serialize_session(definition), registry);
    const session::SessionBuilder builder(registry, contracts);
    const auto resolved = builder.resolve(restored);
    const auto preset = session::make_preset(resolved, "gain_graph", {"gain_preset", ""},
        {{"gain_graph", "params", "gain", 0.25}});
    const auto candidate = session::with_preset(restored, builder, "gain_graph",
        session::deserialize_preset(session::serialize_preset(preset)));
    const auto built = builder.build(candidate);
    if (built.resolved.initial_parameters.size() != 1) return 1;
    if (built.runtime.host->graph_count() != 1 ||
        built.resolved.audio_outputs.at("output") != 0 ||
        built.resolved.parameter({"gain_graph", "params", "gain"}).default_value
            != 0.5) return 1;
    std::cout << "grafite external consumer PASS\n";
    return 0;
}
