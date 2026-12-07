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
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/core/composite_node.hpp"
#include "grafite/core/engine.hpp"
#include "grafite/core/execution_domain.hpp"
#include "grafite/event/midi_event.hpp"

namespace {

using namespace grafite;

// A stateful, event-controlled stereo transform. The output depends on
// the absolute timeline, event offsets, the full ProcessSpec and state.
class Voice final : public Node {
public:
    Voice()
    {
        (void)add_audio_input(2);
        (void)add_audio_output(2);
        (void)add_event_input();
        (void)add_event_output();
    }

    void prepare(const ProcessSpec& spec) override
    {
        spec_ = spec;
        reset();
    }

    void reset() noexcept override
    {
        gain_ = 1.0F;
    }

    void process(const ProcessContext& context) noexcept override
    {
        const auto audio = context.audio_input(AudioInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        const auto events = context.event_input(EventInputIndex{0});
        auto out_events = context.event_output(EventOutputIndex{0});
        GRAFITE_CHECK(context.frames() <= spec_.max_block_size);
        GRAFITE_CHECK(out_events.capacity() == spec_.max_events_per_port);
        std::size_t index = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (index < events.size() &&
                   events[index].frame_offset() == i) {
                gain_ = static_cast<Sample>(
                    event::MidiEvent::byte(events[index], 2)
                );
                const bool pushed = out_events.push(events[index++]);
                GRAFITE_CHECK(pushed);
                (void)pushed;
            }
            for (ChannelCount ch = 0; ch < 2; ++ch) {
                output(ch, i) = audio(ch, i) * gain_ +
                    static_cast<Sample>(context.frame_position() + i) +
                    static_cast<Sample>(spec_.sample_rate / 48000.0);
            }
        }
    }

private:
    ProcessSpec spec_;
    Sample gain_ = 1.0F;
};

struct Boundary {
    GraphAudioInputId audio_in;
    GraphAudioOutputId audio_out;
    GraphEventInputId event_in;
    GraphEventOutputId event_out;
};

Boundary add_boundary(Graph& graph)
{
    return {
        graph.add_audio_input("audio in", 2),
        graph.add_audio_output("audio out", 2),
        graph.add_event_input("event in"),
        graph.add_event_output("event out")
    };
}

void connect_boundary(Graph& graph, const Boundary& ports, Node& node)
{
    graph.connect(ports.audio_in, node, AudioInputIndex{0});
    graph.connect(node, AudioOutputIndex{0}, ports.audio_out);
    graph.connect(ports.event_in, node, EventInputIndex{0});
    graph.connect(node, EventOutputIndex{0}, ports.event_out);
}

std::unique_ptr<Graph> voice_graph()
{
    auto graph = std::make_unique<Graph>();
    const auto ports = add_boundary(*graph);
    auto& voice = graph->add_node<Voice>();
    connect_boundary(*graph, ports, voice);
    return graph;
}

std::unique_ptr<Graph> nested_graph()
{
    auto graph = std::make_unique<Graph>();
    const auto ports = add_boundary(*graph);
    auto& inner = graph->add_node<CompositeNode>(voice_graph);
    connect_boundary(*graph, ports, inner);
    return graph;
}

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

void push_event(event::EventBufferView buffer, FrameCount offset, unsigned gain)
{
    const bool pushed = buffer.push(event::MidiEvent::make(
        offset, 0x90, 60, static_cast<std::uint8_t>(gain)
    ));
    GRAFITE_CHECK(pushed);
    (void)pushed;
}

void test_equivalence_and_independent_instances()
{
    const ProcessSpec spec{48000, 8, 2};
    Graph flat;
    const auto flat_ports = add_boundary(flat);
    auto& voice = flat.add_node<Voice>();
    connect_boundary(flat, flat_ports, voice);
    auto reference = std::move(flat).compile(spec);

    Graph parent;
    const auto ports = add_boundary(parent);
    const auto second_ports = Boundary{
        parent.add_audio_input("second audio", 2),
        parent.add_audio_output("second output", 2),
        parent.add_event_input("second event"),
        parent.add_event_output("second event output")
    };
    auto& nested = parent.add_node<CompositeNode>(nested_graph);
    auto& second = parent.add_node<CompositeNode>(voice_graph);
    GRAFITE_CHECK(nested.ports().size() == 4);
    connect_boundary(parent, ports, nested);
    connect_boundary(parent, second_ports, second);
    auto compiled = std::move(parent).compile(spec);

    auto ref_in = reference.audio_input_buffer(flat_ports.audio_in);
    auto input = compiled.audio_input_buffer(ports.audio_in);
    auto second_in = compiled.audio_input_buffer(second_ports.audio_in);
    auto ref_events = reference.event_input_buffer(flat_ports.event_in);
    auto events = compiled.event_input_buffer(ports.event_in);
    auto second_events = compiled.event_input_buffer(second_ports.event_in);
    auto ref_out = reference.audio_output_buffer(flat_ports.audio_out);
    auto output = compiled.audio_output_buffer(ports.audio_out);
    auto second_out = compiled.audio_output_buffer(second_ports.audio_out);
    const auto* ref_event_out =
        &reference.event_output_buffer(flat_ports.event_out);
    const auto* event_out = &compiled.event_output_buffer(ports.event_out);
    const auto* second_event_out =
        &compiled.event_output_buffer(second_ports.event_out);

    auto moved = std::move(compiled);
    for (ChannelCount ch = 0; ch < 2; ++ch) {
        for (FrameCount i = 0; i < 8; ++i) {
            ref_in(ch, i) = input(ch, i) = second_in(ch, i) =
                static_cast<Sample>(ch + i + 1);
        }
    }

    push_event(ref_events, 2, 3);
    push_event(ref_events, 7, 4);
    push_event(events, 2, 3);
    push_event(events, 7, 4);
    push_event(second_events, 0, 2);
    reference.process(8, 100);
    moved.process(8, 100);

    GRAFITE_CHECK(event_out->size() == 2 && second_event_out->size() == 1);
    GRAFITE_CHECK(output(0, 0) == 102.0F);
    GRAFITE_CHECK(output(1, 2) == 115.0F);
    GRAFITE_CHECK(second_out(0, 0) == 103.0F);
    for (std::size_t i = 0; i < 2; ++i) {
        GRAFITE_CHECK(event_out->view()[i].frame_offset() ==
               ref_event_out->view()[i].frame_offset());
        for (std::size_t b = 0; b < 3; ++b) {
            GRAFITE_CHECK(event::MidiEvent::byte(event_out->view()[i], b) ==
                   event::MidiEvent::byte(ref_event_out->view()[i], b));
        }
    }
    for (ChannelCount ch = 0; ch < 2; ++ch) {
        for (FrameCount i = 0; i < 8; ++i) {
            GRAFITE_CHECK(output(ch, i) == ref_out(ch, i));
        }
    }

    reference.clear_event_inputs();
    moved.clear_event_inputs();
    moved.process(0, 108);
    GRAFITE_CHECK(event_out->size() == 2 && output(0, 0) == 102.0F);
    reference.process(3, 108);
    moved.process(3, 108);
    GRAFITE_CHECK(event_out->size() == 0 && second_event_out->size() == 0);
    for (ChannelCount ch = 0; ch < 2; ++ch) {
        for (FrameCount i = 0; i < 3; ++i) {
            GRAFITE_CHECK(output(ch, i) == ref_out(ch, i));
        }
    }
    GRAFITE_CHECK(output(0, 0) == 113.0F);
    GRAFITE_CHECK(second_out(0, 0) == 111.0F);

    moved.reset();
    reference.reset();
    reference.process(1, 0);
    moved.process(1, 0);
    GRAFITE_CHECK(output(0, 0) == ref_out(0, 0));
    GRAFITE_CHECK(output(0, 0) == 2.0F && second_out(0, 0) == 2.0F);
}

void test_reprepare_and_schema()
{
    expect_invalid([] { CompositeNode node(CompositeNode::GraphFactory{}); });
    expect_invalid([] {
        CompositeNode node([] { return std::unique_ptr<Graph>{}; });
    });

    enum class Mode { normal, reordered, wrong_schema, null_graph, throws };
    Mode mode = Mode::normal;
    CompositeNode node([&]() -> std::unique_ptr<Graph> {
        if (mode == Mode::null_graph) {
            return nullptr;
        }
        if (mode == Mode::throws) {
            throw std::invalid_argument("factory failure");
        }
        if (mode == Mode::wrong_schema) {
            auto graph = voice_graph();
            (void)graph->add_event_input("extra");
            return graph;
        }
        if (mode == Mode::reordered) {
            auto graph = std::make_unique<Graph>();
            // Numeric IDs and cross-direction order may change.
            const auto event_out = graph->add_event_output("event out");
            const auto audio_out = graph->add_audio_output("audio out", 2);
            const auto event_in = graph->add_event_input("event in");
            const auto audio_in = graph->add_audio_input("audio in", 2);
            auto& voice = graph->add_node<Voice>();
            connect_boundary(*graph, {audio_in, audio_out, event_in, event_out},
                             voice);
            return graph;
        }
        return voice_graph();
    });
    node.reset();  // valid before first prepare
    node.process(ProcessContext{});  // zero block

    AudioBuffer in(2, 8), out(2, 8);
    event::EventBuffer event_in(2), event_out(2);
    std::array<ConstAudioBufferView, 1> inputs{in.view()};
    std::array<AudioBufferView, 1> outputs{out.view()};
    std::array<event::ConstEventBufferView, 1> event_inputs{};
    std::array<event::EventBufferView, 1> event_outputs{event_out.view()};
    const auto process = [&](FrameCount frames, FrameIndex position) {
        event_inputs[0] = std::as_const(event_in).view();
        node.process(ProcessContext{
            frames, position, inputs, outputs, event_inputs, event_outputs
        });
    };
    in.view()(0, 0) = 2.0F;
    node.prepare({48000, 8, 2});
    push_event(event_in.view(), 0, 3);
    process(1, 5);
    GRAFITE_CHECK(out.view()(0, 0) == 12.0F && event_out.size() == 1);
    event_in.clear();

    for (const auto failure : {Mode::wrong_schema, Mode::null_graph,
                               Mode::throws}) {
        mode = failure;
        expect_invalid([&] { node.prepare({96000, 4, 2}); });
        process(1, 6);
        GRAFITE_CHECK(out.view()(0, 0) == 13.0F && event_out.empty());
    }

    mode = Mode::reordered;
    expect_invalid([&] { node.prepare({0, 4, 2}); });
    process(1, 6);
    GRAFITE_CHECK(out.view()(0, 0) == 13.0F);
    node.prepare({96000, 4, 2});
    process(1, 6);
    GRAFITE_CHECK(out.view()(0, 0) == 10.0F); // fresh state, new sample rate
    node.reset();
    process(1, 0);
    GRAFITE_CHECK(out.view()(0, 0) == 4.0F);
}

void test_unconnected_and_multiple_buses()
{
    Graph parent;
    const auto audio_out = parent.add_audio_output("out", 2);
    const auto silent_out = parent.add_audio_output("silent", 1);
    const auto event_out = parent.add_event_output("event");
    const auto empty_out = parent.add_event_output("empty");
    auto& node = parent.add_node<CompositeNode>([] {
        auto child = voice_graph();
        (void)child->add_audio_input("unused", 1);
        (void)child->add_audio_output("silent", 1);
        (void)child->add_event_input("unused");
        (void)child->add_event_output("empty");
        return child;
    });
    parent.connect(node, AudioOutputIndex{0}, audio_out);
    parent.connect(node, AudioOutputIndex{1}, silent_out);
    parent.connect(node, EventOutputIndex{0}, event_out);
    parent.connect(node, EventOutputIndex{1}, empty_out);
    auto compiled = std::move(parent).compile({48000, 8, 0});
    compiled.process(3, 10);
    GRAFITE_CHECK(compiled.audio_output_buffer(audio_out)(1, 2) == 13.0F);
    GRAFITE_CHECK(compiled.audio_output_buffer(silent_out)(0, 2) == 0.0F);
    GRAFITE_CHECK(compiled.event_output_buffer(event_out).empty());
    GRAFITE_CHECK(compiled.event_output_buffer(empty_out).empty());
}

void test_engine_and_domain()
{
    const ProcessSpec spec{48000, 8, 2};
    Graph parent;
    const auto in = parent.add_audio_input("in", 2);
    const auto out = parent.add_audio_output("out", 2);
    auto& node = parent.add_node<CompositeNode>(nested_graph);
    parent.connect(in, node, AudioInputIndex{0});
    parent.connect(node, AudioOutputIndex{0}, out);
    Engine engine(std::move(parent).compile(spec));
    auto input = engine.audio_input_buffer(in);
    auto output = engine.audio_output_buffer(out);
    engine.clear_audio_inputs(3);
    input(1, 2) = 4;
    engine.process(3);
    GRAFITE_CHECK(engine.frame_position() == 3 && output(1, 2) == 7.0F);
    engine.process(0);
    GRAFITE_CHECK(engine.frame_position() == 3);
    engine.reset();
    GRAFITE_CHECK(engine.frame_position() == 0);

    Graph first;
    const auto first_in = first.add_audio_input("in", 2);
    const auto first_out = first.add_audio_output("out", 2);
    auto& a = first.add_node<CompositeNode>(voice_graph);
    first.connect(first_in, a, AudioInputIndex{0});
    first.connect(a, AudioOutputIndex{0}, first_out);
    Graph second;
    const auto second_in = second.add_audio_input("in", 2);
    const auto second_out = second.add_audio_output("out", 2);
    auto& b = second.add_node<CompositeNode>(nested_graph);
    second.connect(second_in, b, AudioInputIndex{0});
    second.connect(b, AudioOutputIndex{0}, second_out);
    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(first).compile(spec));
    const std::array routes{
        DomainAudioConnection{{{2}, first_out}, {{1}, second_in}}
    };
    ExecutionDomain domain(
        std::move(second).compile(spec), std::move(additional), routes
    );
    auto domain_in = domain.qualified_audio_input_buffer({{2}, first_in});
    auto domain_out = domain.audio_output_buffer(second_out);
    domain.clear_audio_inputs(3);
    domain_in(1, 2) = 4;
    domain.process(3);
    GRAFITE_CHECK(domain.frame_position() == 3 && domain_out(1, 2) == 10.0F);
    domain.clear_audio_inputs(1);
    domain.process(1);
    GRAFITE_CHECK(domain_out(0, 0) == 8.0F && domain.frame_position() == 4);
    domain.reset();
    GRAFITE_CHECK(domain.frame_position() == 0);
}

}  // namespace

int main()
{
    test_equivalence_and_independent_instances();
    test_reprepare_and_schema();
    test_unconnected_and_multiple_buses();
    test_engine_and_domain();
}
