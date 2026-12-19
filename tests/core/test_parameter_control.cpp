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
// =============================================================================

#include "../support/check.hpp"

#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/control/parameter_bank.hpp"
#include "grafite/core/composite_node.hpp"
#include "grafite/dsp/gain.hpp"
#include "grafite/event/midi_event.hpp"
#include "grafite/io/engine_audio_processor.hpp"
#include "grafite/io/domain_audio_processor.hpp"

namespace {
using namespace grafite;
using namespace grafite::event;
using namespace grafite::io;

template <typename F>
void expect_invalid(F&& operation)
{
    bool rejected = false;
    try {
        operation();
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
}

ParameterDescriptor descriptor()
{
    return {{17}, "cutoff", "Cutoff", "Hz", 20, 20000, 1000};
}

void test_parameter_payload()
{
    const ParameterId id{0x12345678};
    const auto encoded = ParameterEvent::make(7, id, -1.0);
    const std::array<unsigned, 12> expected{
        0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0, 0, 0, 0xf0, 0xbf
    };
    GRAFITE_CHECK(encoded.payload_size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        GRAFITE_CHECK(std::to_integer<unsigned>(encoded.payload()[i]) == expected[i]);
    }
    for (double value : {-1.0, -0.0, 0.0, 1.0,
                         std::numeric_limits<double>::denorm_min(),
                         std::numeric_limits<double>::max(),
                         std::numeric_limits<double>::lowest()}) {
        const auto decoded = ParameterEvent::decode(
            ParameterEvent::make(0, id, value));
        GRAFITE_CHECK(decoded && decoded->id == id && decoded->value == value);
        GRAFITE_CHECK(std::signbit(decoded->value) == std::signbit(value));
    }
}

void test_parameters()
{
    auto d = descriptor();
    ParameterBank bank({d});
    GRAFITE_CHECK(bank.descriptors().size() == 1 && bank.value(0) == 1000);
    const auto event = ParameterEvent::make(7, d.id, 1234.125);
    GRAFITE_CHECK(event.type() == EventType::parameter && event.payload_size() == 12);
    const auto change = ParameterEvent::decode(event.with_frame_offset(2));
    GRAFITE_CHECK(change && change->id == d.id && change->value == 1234.125);
    GRAFITE_CHECK(event.frame_offset() == 7);
    GRAFITE_CHECK(event.with_frame_offset(2).frame_offset() == 2);
    const auto applied = bank.apply(event);
    GRAFITE_CHECK(applied == ParameterUpdate::applied && bank.value(0) == 1234.125);
    const auto outside = bank.apply(ParameterEvent::make(0, d.id, 20001));
    GRAFITE_CHECK(outside == ParameterUpdate::out_of_range && bank.value(0) == 1234.125);
    const auto unknown = bank.apply(ParameterEvent::make(0, {18}, 100));
    GRAFITE_CHECK(unknown == ParameterUpdate::unknown_id);
    const auto midi = bank.apply(MidiEvent::make(0, 0x90, 60, 100));
    GRAFITE_CHECK(midi == ParameterUpdate::not_parameter);
    GRAFITE_CHECK(!ParameterEvent::decode(MidiEvent::make(0, 0x90)));
    GRAFITE_CHECK(ParameterEvent::make(0, {}, 1).type() == EventType::invalid);
    GRAFITE_CHECK(ParameterEvent::make(0, d.id,
        std::numeric_limits<double>::infinity()).type() == EventType::invalid);
    GRAFITE_CHECK(ParameterEvent::make(0, d.id,
        std::numeric_limits<double>::quiet_NaN()).type() == EventType::invalid);
    bank.reset();
    GRAFITE_CHECK(bank.value(0) == d.default_value);
    expect_invalid([&] { ParameterBank bad({d, d}); });
    auto duplicate = d;
    duplicate.id = {18};
    expect_invalid([&] { ParameterBank bad({d, duplicate}); });
    d.default_value = -1;
    expect_invalid([&] { ParameterBank bad({d}); });
    d = descriptor();
    d.minimum = d.maximum;
    expect_invalid([&] { ParameterBank bad({d}); });
    expect_invalid([] { dsp::GainNode bad(0); });
    expect_invalid([] { dsp::GainNode bad(1, 5); });
}

void test_discrete_parameters()
{
    const ParameterDescriptor d{{19}, "mode", "Mode", "", -2, 5, 0,
                                {{-2, "negative"}, {0, "off"}, {5, "high"}}};
    validate_parameter_descriptor(d);
    GRAFITE_CHECK(d.discrete() && d.accepts(-2) && d.accepts(0) && d.accepts(5));
    GRAFITE_CHECK(!d.accepts(-1) && !d.accepts(0.5) && !d.accepts(4));
    GRAFITE_CHECK(!d.accepts(std::numeric_limits<double>::quiet_NaN()));
    GRAFITE_CHECK(!descriptor().discrete() && descriptor().accepts(1000.25));
    ParameterBank bank({d});
    GRAFITE_CHECK(bank.apply(ParameterEvent::make(0, d.id, 5)) ==
                  ParameterUpdate::applied);
    for (double bad : {-1.0, 0.5, 4.0, 6.0}) {
        GRAFITE_CHECK(bank.apply(ParameterEvent::make(0, d.id, bad)) ==
                      ParameterUpdate::out_of_range);
        GRAFITE_CHECK(bank.value(0) == 5);
    }
    GRAFITE_CHECK(bank.apply(ParameterEvent::make_initial(0, d.id, -2)) ==
                  ParameterUpdate::applied && bank.value(0) == -2);
    bank.reset();
    GRAFITE_CHECK(bank.value(0) == 0);
    const auto reject = [&](auto mutate) {
        auto wrong = d;
        mutate(wrong);
        expect_invalid([&] { ParameterBank bad({wrong}); });
    };
    reject([](auto& x) { x.default_value = 1; });
    reject([](auto& x) { x.minimum = -3; });
    reject([](auto& x) { x.maximum = 6; });
    reject([](auto& x) { x.choices.resize(1); });
    reject([](auto& x) { x.choices[1].value = -2; });
    reject([](auto& x) { x.choices[1].value = 6; });
    reject([](auto& x) { x.choices[1].key = x.choices[0].key; });
    reject([](auto& x) { x.choices[1].key = "bad/key"; });
    reject([](auto& x) { x.choices[1].key = std::string(65, 'a'); });
    reject([](auto& x) { x.choices.resize(max_parameter_choices + 1); });
    auto changed = d;
    changed.choices[1].key = "neutral";
    GRAFITE_CHECK(changed != d);
}

struct Ports {
    GraphAudioInputId audio_in;
    GraphAudioOutputId audio_out;
    GraphEventInputId control;
};

Ports boundary(Graph& graph)
{
    return {graph.add_audio_input("in", 2),
            graph.add_audio_output("out", 2),
            graph.add_event_input("control")};
}

void connect(Graph& graph, Ports ports, Node& node)
{
    graph.connect(ports.audio_in, node, AudioInputIndex{0});
    graph.connect(node, AudioOutputIndex{0}, ports.audio_out);
    graph.connect(ports.control, node, EventInputIndex{0});
    for (const auto& d : node.parameter_descriptors(EventInputIndex{0})) {
        graph.expose_parameter(ports.control, d);
    }
}

std::unique_ptr<Graph> module(double initial = 1)
{
    auto graph = std::make_unique<Graph>();
    const auto ports = boundary(*graph);
    auto& node = graph->add_node<dsp::GainNode>(2, initial);
    connect(*graph, ports, node);
    return graph;
}

std::unique_ptr<Graph> nested()
{
    auto graph = std::make_unique<Graph>();
    const auto ports = boundary(*graph);
    auto& composite = graph->add_node<CompositeNode>([] { return module(); });
    connect(*graph, ports, composite);
    return graph;
}

void test_schema()
{
    Graph graph;
    auto p = boundary(graph);
    const auto output = graph.add_event_output("out");
    auto d = descriptor();
    graph.expose_parameter(p.control, d);
    expect_invalid([&] { graph.expose_parameter(p.control, d); });
    expect_invalid([&] {
        graph.expose_parameter(GraphEventInputId{output.value}, d);
    });
    const auto other = graph.add_event_input("other");
    graph.expose_parameter(other, d); // ID/key scope is per port
    GRAFITE_CHECK(graph.parameters().size() == 2);
    auto compiled = std::move(graph).compile({48000, 8, 4});
    GRAFITE_CHECK(compiled.parameters()[0].descriptor == d);

    double initial = 1;
    CompositeNode node([&] { return module(initial); });
    GRAFITE_CHECK(node.parameter_descriptors(EventInputIndex{0}).size() == 1);
    GRAFITE_CHECK(node.parameter_descriptors(EventInputIndex{1}).empty());
    node.prepare({48000, 8, 4});
    initial = 2;
    expect_invalid([&] { node.prepare({48000, 8, 4}); });
    GRAFITE_CHECK(node.parameter_descriptors(EventInputIndex{0})[0].default_value == 1);

    // An internal parameter is private unless explicitly exposed.
    CompositeNode hidden([] {
        auto graph = std::make_unique<Graph>();
        auto ports = boundary(*graph);
        auto& gain = graph->add_node<dsp::GainNode>(2);
        graph->connect(ports.audio_in, gain, AudioInputIndex{0});
        graph->connect(gain, AudioOutputIndex{0}, ports.audio_out);
        graph->connect(ports.control, gain, EventInputIndex{0});
        return graph;
    });
    GRAFITE_CHECK(hidden.parameter_descriptors(EventInputIndex{0}).empty());
}

void submit(ScheduledEventQueue& queue, FrameIndex frame, double value,
            ParameterId id = dsp::GainNode::gain_id)
{
    const auto result = queue.submit(frame, ParameterEvent::make(0, id, value));
    GRAFITE_CHECK(result == SubmitResult::accepted);
    (void)result;
}

void test_sample_accurate_gain()
{
    Graph graph;
    const auto ports = boundary(graph);
    auto& node = graph.add_node<CompositeNode>(nested);
    connect(graph, ports, node);
    Engine engine(std::move(graph).compile({48000, 8, 8}));
    GRAFITE_CHECK(engine.graph().parameters().size() == 1);
    GRAFITE_CHECK(engine.graph().parameters()[0].descriptor.key == "gain");
    EventIngress ingress(engine);
    auto& queue = ingress.add_input(ports.control, 16);
    EngineAudioProcessor adapter(engine, {ports.audio_in}, {ports.audio_out},
                                 &ingress);
    AudioBuffer in(2, 8), out(2, 8);
    for (FrameCount i = 0; i < 8; ++i) {
        in.view()(0, i) = 2;
        in.view()(1, i) = -3;
    }
    std::array<ConstAudioBufferView, 1> inputs{in.view()};
    std::array<AudioBufferView, 1> outputs{out.view()};
    submit(queue, 2, 0.5);
    submit(queue, 2, 0.25);
    submit(queue, 3, 5); // out of range, ignored
    submit(queue, 4, 3);
    submit(queue, 5, 0, {99}); // unknown ID, ignored
    submit(queue, 7, 0);
    adapter.process(inputs, outputs, 4);
    GRAFITE_CHECK(outputs[0](0, 0) == 2 && outputs[0](0, 1) == 2);
    GRAFITE_CHECK(outputs[0](0, 2) == 0.5F && outputs[0](0, 3) == 0.5F);
    GRAFITE_CHECK(outputs[0](1, 2) == -0.75F);
    adapter.process(inputs, outputs, 3);
    GRAFITE_CHECK(outputs[0](0, 0) == 6 && outputs[0](0, 2) == 6);
    adapter.process(inputs, outputs, 0);
    GRAFITE_CHECK(engine.frame_position() == 7);
    adapter.process(inputs, outputs, 1);
    GRAFITE_CHECK(outputs[0](0, 0) == 0 && engine.frame_position() == 8);
    adapter.process(inputs, outputs, 2);
    GRAFITE_CHECK(outputs[0](0, 1) == 0);
    engine.reset();
    ingress.reset();
    adapter.process(inputs, outputs, 1);
    GRAFITE_CHECK(outputs[0](0, 0) == 2 && outputs[0](1, 0) == -3);
}

void test_domain_scope()
{
    Graph a, b;
    auto pa = boundary(a), pb = boundary(b);
    auto& ga = a.add_node<dsp::GainNode>(2);
    auto& gb = b.add_node<dsp::GainNode>(2, 2);
    connect(a, pa, ga);
    connect(b, pb, gb);
    const ProcessSpec spec{48000, 8, 4};
    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(b).compile(spec));
    ExecutionDomain domain(std::move(a).compile(spec), std::move(additional));
    EventIngress ingress(domain);
    auto& qa = ingress.add_input({{1}, pa.control}, 4);
    auto& qb = ingress.add_input({{2}, pb.control}, 4);
    DomainAudioProcessor adapter(domain, {{{1}, pa.audio_in}, {{2}, pb.audio_in}},
                                 {{{1}, pa.audio_out}, {{2}, pb.audio_out}},
                                 &ingress);
    AudioBuffer input(2, 8), out_a(2, 8), out_b(2, 8);
    for (FrameCount i = 0; i < 8; ++i) {
        input.view()(0, i) = 1;
    }
    std::array<ConstAudioBufferView, 2> inputs{input.view(), input.view()};
    std::array<AudioBufferView, 2> outputs{out_a.view(), out_b.view()};
    submit(qa, 1, 0.5);
    submit(qb, 2, 4);
    adapter.process(inputs, outputs, 3);
    GRAFITE_CHECK(outputs[0](0, 0) == 1 && outputs[0](0, 1) == 0.5F);
    GRAFITE_CHECK(outputs[1](0, 1) == 2 && outputs[1](0, 2) == 4);
}

}  // namespace

int main()
{
    test_parameter_payload();
    test_parameters();
    test_discrete_parameters();
    test_schema();
    test_sample_accurate_gain();
    test_domain_scope();
}
