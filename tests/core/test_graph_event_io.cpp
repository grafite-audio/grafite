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

#include <stdexcept>
#include <type_traits>
#include <utility>

#include "grafite/core/graph.hpp"
#include "grafite/event/midi_event.hpp"

namespace {

using namespace grafite;

class Relay final : public Node {
public:
    Relay()
    {
        (void)add_event_input();
        (void)add_event_output();
    }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.event_input(EventInputIndex{0});
        auto output = context.event_output(EventOutputIndex{0});
        for (std::size_t i = 0; i < input.size(); ++i) {
            const bool pushed = output.push(input[i]);
            GRAFITE_CHECK(pushed);
            (void)pushed;
        }
    }
};

template <typename Exception, typename Function>
void expect_exception(Function&& function)
{
    bool caught = false;
    try {
        std::forward<Function>(function)();
    } catch (const Exception&) {
        caught = true;
    }
    GRAFITE_CHECK(caught);
}

void test_structure()
{
    static_assert(!std::is_same_v<GraphEventInputId, GraphEventOutputId>);
    static_assert(!std::is_same_v<GraphEventInputId, GraphAudioInputId>);
    Graph graph;
    Graph other;
    auto& first = graph.add_node<Relay>();
    auto& second = graph.add_node<Relay>();
    auto& foreign = other.add_node<Relay>();
    const auto audio = graph.add_audio_input("events", 1);
    const auto input = graph.add_event_input("events");
    const auto output = graph.add_event_output("events");
    GRAFITE_CHECK(audio.value != input.value && input.value != output.value);
    GRAFITE_CHECK(graph.event_ports().size() == 2);
    GRAFITE_CHECK(graph.event_ports()[0].name == "events");
    GRAFITE_CHECK(graph.event_ports()[1].direction == GraphPortDirection::output);

    expect_exception<std::invalid_argument>([&] {
        (void)graph.add_event_input("");
    });
    expect_exception<std::invalid_argument>([&] {
        (void)graph.add_event_input("events");
    });
    expect_exception<std::invalid_argument>([&] {
        (void)graph.add_event_output("events");
    });
    expect_exception<std::invalid_argument>([&] {
        graph.connect(GraphEventInputId{audio.value}, first, EventInputIndex{0});
    });
    expect_exception<std::invalid_argument>([&] {
        graph.connect(GraphEventInputId{output.value}, first, EventInputIndex{0});
    });
    expect_exception<std::invalid_argument>([&] {
        graph.connect(input, foreign, EventInputIndex{0});
    });
    expect_exception<std::invalid_argument>([&] {
        graph.connect(foreign, EventOutputIndex{0}, output);
    });
    expect_exception<std::out_of_range>([&] {
        graph.connect(input, first, EventInputIndex{1});
    });
    expect_exception<std::out_of_range>([&] {
        graph.connect(first, EventOutputIndex{1}, output);
    });

    graph.connect(input, first, EventInputIndex{0});
    expect_exception<std::invalid_argument>([&] {
        graph.connect(input, first, EventInputIndex{0});
    });
    expect_exception<std::invalid_argument>([&] {
        graph.connect(second, EventOutputIndex{0}, first, EventInputIndex{0});
    });

    graph.connect(first, EventOutputIndex{0}, second, EventInputIndex{0});
    expect_exception<std::invalid_argument>([&] {
        graph.connect(input, second, EventInputIndex{0});
    });
    graph.connect(second, EventOutputIndex{0}, output);
    expect_exception<std::invalid_argument>([&] {
        graph.connect(first, EventOutputIndex{0}, output);
    });
}

void test_runtime()
{
    Graph graph;
    // Register the downstream node first to exercise topological ordering.
    auto& downstream = graph.add_node<Relay>();
    auto& upstream = graph.add_node<Relay>();
    auto& parallel = graph.add_node<Relay>();
    const auto input = graph.add_event_input("in");
    const auto out = graph.add_event_output("out");
    const auto alias = graph.add_event_output("alias");
    const auto fanout = graph.add_event_output("fanout");
    const auto empty = graph.add_event_output("empty");
    graph.connect(input, upstream, EventInputIndex{0});
    graph.connect(input, parallel, EventInputIndex{0});
    graph.connect(upstream, EventOutputIndex{0}, downstream, EventInputIndex{0});
    graph.connect(downstream, EventOutputIndex{0}, out);
    graph.connect(downstream, EventOutputIndex{0}, alias);
    graph.connect(parallel, EventOutputIndex{0}, fanout);

    auto compiled = std::move(graph).compile(ProcessSpec{48000, 16, 2});
    GRAFITE_CHECK(compiled.event_ports().size() == 5);
    auto in = compiled.event_input_buffer(input);
    const auto* result = &compiled.event_output_buffer(out);
    const auto* parallel_result = &compiled.event_output_buffer(fanout);
    GRAFITE_CHECK(result == &compiled.event_output_buffer(alias));
    GRAFITE_CHECK(compiled.event_output_buffer(empty).view().empty());
    GRAFITE_CHECK(in.capacity() == 2);

    expect_exception<std::invalid_argument>([&] {
        (void)compiled.event_input_buffer(GraphEventInputId{out.value});
    });
    expect_exception<std::invalid_argument>([&] {
        (void)compiled.event_output_buffer(GraphEventOutputId{input.value});
    });

    const bool first = in.push(event::MidiEvent::make(1, 0x90, 60, 100));
    const bool second = in.push(event::MidiEvent::make(7, 0x80, 60, 0));
    const bool overflow = in.push(event::MidiEvent::make(7, 0x90, 64, 100));
    GRAFITE_CHECK(first && second && !overflow);

    compiled.process(8, 100);
    for (const auto* buffer : {result, parallel_result}) {
        const auto view = buffer->view();
        GRAFITE_CHECK(view.size() == 2);
        GRAFITE_CHECK(view[0].frame_offset() == 1);
        GRAFITE_CHECK(view[1].frame_offset() == 7);
        GRAFITE_CHECK(event::MidiEvent::byte(view[0], 0) == 0x90);
        GRAFITE_CHECK(event::MidiEvent::byte(view[1], 0) == 0x80);
    }

    auto moved = std::move(compiled);
    moved.clear_event_inputs();
    GRAFITE_CHECK(in.empty());
    moved.process(0, 108);
    GRAFITE_CHECK(result->view().size() == 2);
    moved.process(3, 108);
    GRAFITE_CHECK(result->view().empty());
    GRAFITE_CHECK(parallel_result->view().empty());

    const bool pushed = in.push(event::MidiEvent::make(2, 0x90, 72, 90));
    GRAFITE_CHECK(pushed);
    moved.process(3, 111);
    GRAFITE_CHECK(result->view().size() == 1);
    GRAFITE_CHECK(result->view()[0].frame_offset() == 2);
    GRAFITE_CHECK(event::MidiEvent::byte(result->view()[0], 1) == 72);
}

class InvalidSource final : public Node {
public:
    InvalidSource() { (void)add_event_output(); }
    void process(const ProcessContext& context) noexcept override
    {
        auto out = context.event_output(EventOutputIndex{0});
        GRAFITE_CHECK(out.push(event::MidiEvent::make(2, 0x90, 60, 100)));
        GRAFITE_CHECK(out.push(event::MidiEvent::make(1, 0x80, 60, 0)));
    }
};

void test_invalid_timing()
{
    Graph graph;
    auto& relay = graph.add_node<Relay>();
    auto& bad = graph.add_node<InvalidSource>();
    const auto input = graph.add_event_input("in");
    const auto output = graph.add_event_output("out");
    const auto invalid_output = graph.add_event_output("bad");
    graph.connect(input, relay, EventInputIndex{0});
    graph.connect(relay, EventOutputIndex{0}, output);
    graph.connect(bad, EventOutputIndex{0}, invalid_output);
    auto compiled = std::move(graph).compile({48000, 8, 4});
    auto in = compiled.event_input_buffer(input);
    GRAFITE_CHECK(in.push(event::MidiEvent::make(2, 0x90, 60, 100)));
    GRAFITE_CHECK(in.push(event::MidiEvent::make(1, 0x80, 60, 0)));
    compiled.process(8, 0);
    GRAFITE_CHECK(compiled.invalid_event_sequences() == 2);
    GRAFITE_CHECK(in.empty());
    GRAFITE_CHECK(compiled.event_output_buffer(output).empty());
    GRAFITE_CHECK(compiled.event_output_buffer(invalid_output).empty());

    GRAFITE_CHECK(in.push(event::MidiEvent::make(8, 0x90, 60, 100)));
    compiled.process(8, 8);
    GRAFITE_CHECK(compiled.invalid_event_sequences() == 4);
    GRAFITE_CHECK(in.empty());

    GRAFITE_CHECK(in.push(event::MidiEvent::make(2, 0x90, 60, 100)));
    GRAFITE_CHECK(in.push(event::MidiEvent::make(2, 0x80, 60, 0)));
    compiled.process(8, 16);
    const auto& events = compiled.event_output_buffer(output);
    GRAFITE_CHECK(events.size() == 2);
    GRAFITE_CHECK(event::MidiEvent::byte(events[0], 0) == 0x90);
    GRAFITE_CHECK(event::MidiEvent::byte(events[1], 0) == 0x80);
    GRAFITE_CHECK(compiled.invalid_event_sequences() == 5);
    compiled.reset();
    GRAFITE_CHECK(compiled.invalid_event_sequences() == 0);
}

void test_zero_capacity()
{
    Graph graph;
    auto& node = graph.add_node<Relay>();
    const auto input = graph.add_event_input("in");
    const auto output = graph.add_event_output("out");
    graph.connect(input, node, EventInputIndex{0});
    graph.connect(node, EventOutputIndex{0}, output);
    auto compiled = std::move(graph).compile(ProcessSpec{48000, 8, 0});
    auto in = compiled.event_input_buffer(input);
    const bool pushed = in.push(event::MidiEvent::make(0, 0x90, 60, 100));
    GRAFITE_CHECK(!pushed);
    compiled.process(8, 0);
    GRAFITE_CHECK(compiled.event_output_buffer(output).view().empty());
}

}  // namespace

int main()
{
    test_structure();
    test_runtime();
    test_zero_capacity();
    test_invalid_timing();
}
