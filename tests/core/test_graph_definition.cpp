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

#include "../support/check.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

#include "grafite/core/engine.hpp"
#include "grafite/core/graph_definition.hpp"
#include "grafite/dsp/builtin_modules.hpp"
#include "grafite/event/midi_event.hpp"
#include "grafite/event/parameter_event.hpp"

namespace {
using namespace grafite;

template <typename Exception = std::invalid_argument, typename F>
void rejects(F&& operation)
{
    try {
        operation();
    } catch (const Exception&) {
        return;
    }
    throw std::runtime_error("Expected graph construction failure");
}

class EventRelay final : public Node {
public:
    EventRelay()
    {
        (void)add_event_input();
        (void)add_event_output();
    }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.event_input(EventInputIndex{0});
        auto output = context.event_output(EventOutputIndex{0});
        for (std::size_t i = 0; i < input.size(); ++i) {
            (void)output.push(input[i]);
        }
    }
};

GraphDefinition gain_definition()
{
    GraphDefinition d;
    // Reverse execution order deliberately.
    d.nodes = {{"second", "grafite.gain", {{"initial_gain", 0.5}}},
               {"first", "grafite.gain", {{"initial_gain", 0.5}}}};
    d.audio_inputs = {{"signal", 1}};
    d.audio_outputs = {{"signal", 1}};
    d.event_inputs = {"control"};
    d.audio_connections = {{{"first", {0}}, {"second", {0}}}};
    d.audio_input_connections = {{"signal", {"first", {0}}}};
    d.audio_output_connections = {{{"second", {0}}, "signal"}};
    d.event_input_connections = {{"control", {"first", {0}}}};
    d.parameters = {{"control", {"first", {0}}, {1}}};
    return d;
}

void test_audio(const GraphBuilder& builder)
{
    const auto d = gain_definition();
    auto a = builder.compile(d, {48000, 8, 8});
    auto b = builder.compile(d, {48000, 8, 8});
    GRAFITE_CHECK_MSG(a.graph.node_count() == 2 &&
          a.graph.node(0).id() == a.bindings.nodes.at("first") &&
          a.graph.node(1).id() == a.bindings.nodes.at("second"),
          "Topological execution with declaration-order IDs");
    GRAFITE_CHECK_MSG(a.graph.parameters().size() == 1 &&
          a.graph.parameters()[0].descriptor.default_value == 0.5 &&
          a.graph.parameters()[0].input.value ==
              a.bindings.event_inputs.at("control").value,
          "Exposed configured parameter");
    Engine first(std::move(a.graph)), second(std::move(b.graph));
    const auto fill = [](Engine& engine, const GraphBindings& ids) {
        auto in = engine.audio_input_buffer(ids.audio_inputs.at("signal"));
        for (FrameCount i = 0; i < 8; ++i) in(0, i) = 1;
    };
    fill(first, a.bindings);
    fill(second, b.bindings);
    auto events = first.event_input_buffer(a.bindings.event_inputs.at("control"));
    GRAFITE_CHECK_MSG(events.push(event::ParameterEvent::make(3, {1}, 1.0)),
          "Submit parameter event");
    first.process(8);
    second.process(8);
    const auto out = first.audio_output_buffer(a.bindings.audio_outputs.at("signal"));
    const auto other = second.audio_output_buffer(b.bindings.audio_outputs.at("signal"));
    for (FrameCount i = 0; i < 8; ++i) {
        GRAFITE_CHECK_MSG(std::abs(out(0, i) - (i < 3 ? 0.25f : 0.5f)) < 1e-6f,
              "Sample-accurate declarative DSP");
        GRAFITE_CHECK_MSG(std::abs(other(0, i) - 0.25f) < 1e-6f,
              "Independent graph instances");
    }
    auto all = d;
    all.parameters.clear();
    all.parameter_buses = {{"control", {"first", {0}}}};
    auto all_built = builder.compile(all, {48000, 8, 8});
    GRAFITE_CHECK_MSG(all_built.graph.parameters().size() == 1 &&
          all_built.graph.parameters()[0].descriptor ==
              first.graph().parameters()[0].descriptor,
          "Whole-bus exposure");
    auto built = builder.build(d);
    GRAFITE_CHECK_MSG(built.graph->node(built.bindings.nodes.at("first")) != nullptr,
          "Uncompiled graph identity");
}

void test_events(const GraphBuilder& builder)
{
    GraphDefinition d;
    d.nodes = {{"a", "test.relay", {}}, {"b", "test.relay", {}}};
    d.event_inputs = {"midi"};
    d.event_outputs = {"midi", "alias"};
    d.event_input_connections = {{"midi", {"a", {0}}}};
    d.event_connections = {{{"a", {0}}, {"b", {0}}}};
    d.event_output_connections = {{{"b", {0}}, "midi"},
                                  {{"b", {0}}, "alias"}};
    auto built = builder.compile(d, {48000, 8, 4});
    auto in = built.graph.event_input_buffer(built.bindings.event_inputs.at("midi"));
    GRAFITE_CHECK_MSG(in.push(event::MidiEvent::make(2, 0x90, 60, 100)), "MIDI input");
    built.graph.process(8, 0);
    for (const auto* name : {"midi", "alias"}) {
        const auto out = built.graph.event_output_buffer(
            built.bindings.event_outputs.at(name)).view();
        GRAFITE_CHECK_MSG(out.size() == 1 && out[0].frame_offset() == 2 &&
              event::MidiEvent::byte(out[0], 0) == 0x90,
              "Event routing through graph");
    }
}

void test_invalid(const GraphBuilder& builder)
{
    auto d = gain_definition();
    d.nodes.push_back(d.nodes.front());
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.nodes[0].type = "missing";
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.nodes[0].config["initial_gain"] = 10.0;
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.audio_inputs.push_back(d.audio_inputs.front());
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.audio_connections[0].source.node = "missing";
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.audio_output_connections[0].destination = "missing";
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.audio_connections[0].source.port = {9};
    rejects<std::out_of_range>([&] { (void)builder.build(d); });
    d = gain_definition();
    d.audio_inputs[0].channels = 2;
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.audio_input_connections.push_back(d.audio_input_connections.front());
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.parameters[0].parameter = {99};
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.parameters[0].destination.node = "second";
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.event_input_connections.push_back({"control", {"second", {0}}});
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.parameters.push_back(d.parameters.front());
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.parameter_buses = {{"control", {"first", {0}}}};
    rejects([&] { (void)builder.build(d); });
    d.parameters.clear();
    d.event_input_connections.push_back({"control", {"second", {0}}});
    rejects([&] { (void)builder.build(d); });
    d = gain_definition();
    d.audio_input_connections.clear();
    d.audio_connections.push_back({{"second", {0}}, {"first", {0}}});
    rejects([&] { (void)builder.compile(d, {48000, 8, 8}); });
    // The failed builds did not change the registry or other definitions.
    auto valid = builder.compile(gain_definition(), {48000, 8, 8});
    GRAFITE_CHECK_MSG(valid.graph.node_count() == 2, "Build after errors");
}

}  // namespace

int main()
{
    try {
        ModuleRegistry registry;
        dsp::register_builtin_modules(registry);
        registry.register_module({"test.relay", "Event relay", {}},
            [](const ModuleConfig&) { return std::make_unique<EventRelay>(); });
        const GraphBuilder builder(registry);
        test_audio(builder);
        test_events(builder);
        test_invalid(builder);
        std::cout << "Graph definition PASS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
