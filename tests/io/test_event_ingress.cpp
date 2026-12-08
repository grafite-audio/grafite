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
#include <atomic>
#include <limits>
#include <memory>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include "grafite/core/composite_node.hpp"
#include "grafite/event/midi_event.hpp"
#include "grafite/io/domain_audio_processor.hpp"
#include "grafite/io/engine_audio_processor.hpp"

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

void submit(ScheduledEventQueue& queue, FrameIndex frame, unsigned value)
{
    const auto result = queue.submit(
        frame, MidiEvent::make(99, 0x90, 60, static_cast<std::uint8_t>(value))
    );
    GRAFITE_CHECK(result == SubmitResult::accepted);
    (void)result;
}

void test_queue()
{
    expect_invalid([] { ScheduledEventQueue queue(0); });
    ScheduledEventQueue queue(4);
    EventBuffer destination(2);
    submit(queue, 9, 1);
    submit(queue, 10, 2);
    submit(queue, 10, 3);
    submit(queue, 14, 4);
    const auto full = queue.submit(15, MidiEvent::make(0, 0x80));
    GRAFITE_CHECK(full == SubmitResult::full);
    queue.drain(10, 0, destination.view());
    GRAFITE_CHECK(destination.empty() && queue.stats().delivered == 0);
    queue.drain(10, 4, destination.view());
    GRAFITE_CHECK(destination.size() == 2);
    GRAFITE_CHECK(destination[0].frame_offset() == 0);
    GRAFITE_CHECK(destination[1].frame_offset() == 0);
    GRAFITE_CHECK(MidiEvent::byte(destination[0], 2) == 1);
    GRAFITE_CHECK(MidiEvent::byte(destination[1], 2) == 2);
    GRAFITE_CHECK(queue.stats().late == 1 && queue.stats().dropped == 1);
    const auto order = queue.submit(13, MidiEvent::make(0, 0x80));
    GRAFITE_CHECK(order == SubmitResult::out_of_order);
    const auto invalid = queue.submit(15, Event{});
    GRAFITE_CHECK(invalid == SubmitResult::invalid_event);
    submit(queue, 14, 5);
    submit(queue, 18, 6);
    queue.drain(14, 4, destination.view());
    GRAFITE_CHECK(destination.size() == 2);
    GRAFITE_CHECK(MidiEvent::byte(destination[0], 2) == 4);
    GRAFITE_CHECK(MidiEvent::byte(destination[1], 2) == 5);
    queue.drain(18, 1, destination.view());
    GRAFITE_CHECK(destination.size() == 1 && destination[0].frame_offset() == 0);
    queue.drain(19, 1, destination.view());
    GRAFITE_CHECK(destination.empty() && queue.stats().delivered == 5);
    queue.reset();
    submit(queue, 1, 7);
    queue.drain(0, 2, destination.view());
    GRAFITE_CHECK(destination[0].frame_offset() == 1 && queue.stats().late == 0);
    queue.reset();
    submit(queue, std::numeric_limits<FrameIndex>::max(), 8);
    queue.drain(std::numeric_limits<FrameIndex>::max() - 1, 2,
                destination.view());
    GRAFITE_CHECK(destination.size() == 1 && destination[0].frame_offset() == 1);
    queue.reset();
    submit(queue, 0, 1);
    EventBuffer zero(0);
    queue.drain(0, 1, zero.view());
    GRAFITE_CHECK(queue.stats().dropped == 1 && zero.empty());
}

// Stress publication and slot reuse with concurrent producer and consumer.
void test_spsc()
{
    constexpr unsigned count = 20000;
    ScheduledEventQueue queue(32);
    EventBuffer buffer(32);
    std::atomic<bool> done{false};
    std::thread producer([&] {
        for (unsigned i = 0; i < count; ++i) {
            const auto event = MidiEvent::make(
                0, 0x90, 60, static_cast<std::uint8_t>(i % 128)
            );
            while (queue.submit(0, event) == SubmitResult::full) {
                std::this_thread::yield();
            }
        }
        done.store(true, std::memory_order_release);
    });
    unsigned received = 0;
    const auto drain = [&] {
        queue.drain(0, 1, buffer.view());
        for (std::size_t i = 0; i < buffer.size(); ++i) {
            GRAFITE_CHECK(MidiEvent::byte(buffer[i], 2) == received % 128);
            ++received;
        }
    };
    while (!done.load(std::memory_order_acquire)) {
        drain();
        std::this_thread::yield();
    }
    drain();
    producer.join();
    GRAFITE_CHECK(received == count && queue.stats().dropped == 0);
}

class Voice final : public Node {
public:
    Voice()
    {
        (void)add_event_input();
        (void)add_event_output();
        (void)add_audio_output(1);
    }

    void reset() noexcept override { level_ = 0; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto input = context.event_input(EventInputIndex{0});
        auto events = context.event_output(EventOutputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < input.size() && input[cursor].frame_offset() == i) {
                level_ = MidiEvent::byte(input[cursor], 2);
                const bool pushed = events.push(input[cursor++]);
                GRAFITE_CHECK(pushed);
                (void)pushed;
            }
            output(0, i) = level_;
        }
    }

private:
    Sample level_ = 0;
};

struct Fixture {
    Graph graph;
    GraphEventInputId input = graph.add_event_input("in");
    GraphEventInputId unused = graph.add_event_input("unused");
    GraphEventOutputId output = graph.add_event_output("out");
    GraphAudioOutputId audio = graph.add_audio_output("audio", 1);

    Fixture()
    {
        auto& node = graph.add_node<CompositeNode>([] {
            auto child = std::make_unique<Graph>();
            const auto input = child->add_event_input("in");
            const auto output = child->add_event_output("out");
            const auto audio = child->add_audio_output("audio", 1);
            auto& voice = child->add_node<Voice>();
            child->connect(input, voice, EventInputIndex{0});
            child->connect(voice, EventOutputIndex{0}, output);
            child->connect(voice, AudioOutputIndex{0}, audio);
            return child;
        });
        graph.connect(input, node, EventInputIndex{0});
        graph.connect(node, EventOutputIndex{0}, output);
        graph.connect(node, AudioOutputIndex{0}, audio);
    }
};

void test_engine_ingress()
{
    Fixture f;
    Engine engine(std::move(f.graph).compile({48000, 8, 4}));
    const auto* out = &engine.event_output_buffer(f.output);
    auto unused = engine.event_input_buffer(f.unused);
    EventIngress ingress(engine);
    auto& queue = ingress.add_input(f.input, 8);
    expect_invalid([&] { (void)ingress.add_input(f.input, 4); });
    expect_invalid([&] {
        (void)ingress.add_input(GraphEventInputId{f.output.value}, 4);
    });
    expect_invalid([&] {
        (void)ingress.add_input(DomainEventInputAddress{{1}, f.input}, 4);
    });
    Fixture other;
    Engine other_engine(std::move(other.graph).compile({48000, 8, 4}));
    expect_invalid([&] {
        EngineAudioProcessor adapter(other_engine, {}, {other.audio}, &ingress);
    });
    EngineAudioProcessor adapter(engine, {}, {f.audio}, &ingress);
    AudioBuffer audio(1, 8);
    std::array<AudioBufferView, 1> outputs{audio.view()};
    submit(queue, 2, 3);
    submit(queue, 4, 5);
    submit(queue, 7, 9);
    const bool pushed = unused.push(MidiEvent::make(0, 0x90));
    GRAFITE_CHECK(pushed);
    adapter.process({}, outputs, 0);
    GRAFITE_CHECK(engine.frame_position() == 0 && unused.size() == 1);
    adapter.process({}, outputs, 4);
    GRAFITE_CHECK(engine.frame_position() == 4 && unused.empty());
    GRAFITE_CHECK(outputs[0](0, 0) == 0 && outputs[0](0, 1) == 0);
    GRAFITE_CHECK(outputs[0](0, 2) == 3 && outputs[0](0, 3) == 3);
    GRAFITE_CHECK(out->size() == 1 && (*out)[0].frame_offset() == 2);
    adapter.process({}, outputs, 3);
    GRAFITE_CHECK(outputs[0](0, 0) == 5 && outputs[0](0, 2) == 5);
    GRAFITE_CHECK(out->size() == 1 && (*out)[0].frame_offset() == 0);
    adapter.process({}, outputs, 1);
    GRAFITE_CHECK(outputs[0](0, 0) == 9 && engine.frame_position() == 8);
    adapter.process({}, outputs, 2);
    GRAFITE_CHECK(out->empty() && outputs[0](0, 1) == 9);
    submit(queue, 20, 7);
    ingress.reset();
    engine.reset();
    submit(queue, 1, 2);
    adapter.process({}, outputs, 3);
    GRAFITE_CHECK(outputs[0](0, 0) == 0 && outputs[0](0, 1) == 2);
    GRAFITE_CHECK(queue.stats().delivered == 1);
}

void test_merged_ingress()
{
    Fixture f;
    Engine engine(std::move(f.graph).compile({48000, 8, 4}));
    const auto* out = &engine.event_output_buffer(f.output);
    EventIngress ingress(engine);
    expect_invalid([&] { (void)ingress.add_source(f.input, 4); });
    auto& a = ingress.add_input(f.input, 8);
    auto& b = ingress.add_source(f.input, 8);
    auto& c = ingress.add_source(f.input, 8);
    for (std::size_t i = 3; i < ScheduledEventQueue::max_merged_sources; ++i)
        (void)ingress.add_source(f.input, 1);
    expect_invalid([&] { (void)ingress.add_source(f.input, 1); });
    expect_invalid([&] { (void)ingress.add_source(f.unused, 1); });

    // The destination is bounded independently of source capacity.
    // Equal absolute frames use source registration order, then FIFO.
    submit(a, 1, 10);
    submit(a, 1, 11);
    submit(a, 3, 12);
    submit(b, 0, 20);
    submit(b, 1, 21);
    submit(b, 4, 22);
    submit(c, 2, 30);
    ingress.prepare_block(0);
    GRAFITE_CHECK(a.stats().delivered == 0);
    ingress.prepare_block(4);
    engine.process(4);
    GRAFITE_CHECK(out->size() == 4);
    const std::array<unsigned, 4> expected{20, 10, 11, 21};
    for (std::size_t i = 0; i < expected.size(); ++i)
        GRAFITE_CHECK(MidiEvent::byte((*out)[i], 2) == expected[i]);
    GRAFITE_CHECK(a.stats().delivered == 2 && a.stats().dropped == 1);
    GRAFITE_CHECK(b.stats().delivered == 2 && b.stats().dropped == 0);
    GRAFITE_CHECK(c.stats().dropped == 1);
    ingress.prepare_block(1);
    engine.process(1);
    GRAFITE_CHECK(out->size() == 1 && MidiEvent::byte((*out)[0], 2) == 22);
    GRAFITE_CHECK((*out)[0].frame_offset() == 0);

    // Regressive producer frames are still rejected within each queue;
    // late events from distinct queues preserve original absolute order.
    submit(a, 3, 13);
    submit(b, 4, 23);
    submit(c, 2, 31);
    ingress.prepare_block(2);
    engine.process(2);
    GRAFITE_CHECK(out->size() == 3);
    GRAFITE_CHECK(MidiEvent::byte((*out)[0], 2) == 31);
    GRAFITE_CHECK(MidiEvent::byte((*out)[1], 2) == 13);
    GRAFITE_CHECK(MidiEvent::byte((*out)[2], 2) == 23);
    GRAFITE_CHECK(a.stats().late == 1 && b.stats().late == 1 && c.stats().late == 1);
    ingress.reset();
    engine.reset();
    submit(c, 0, 32);
    ingress.prepare_block(1);
    engine.process(1);
    GRAFITE_CHECK(out->size() == 1 && c.stats().delivered == 1 && c.stats().late == 0);
}

void test_concurrent_sources()
{
    Fixture f;
    Engine engine(std::move(f.graph).compile({48000, 8, 64}));
    auto events = engine.event_input_buffer(f.input);
    EventIngress ingress(engine);
    auto& a = ingress.add_input(f.input, 32);
    auto& b = ingress.add_source(f.input, 32);
    constexpr unsigned count = 10000;
    std::atomic<unsigned> done{0};
    const auto produce = [&](ScheduledEventQueue& queue, unsigned note) {
        for (unsigned i = 0; i < count; ++i) {
            const auto event = MidiEvent::make(0, 0x90,
                static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(i % 128));
            while (queue.submit(0, event) == SubmitResult::full)
                std::this_thread::yield();
        }
        done.fetch_add(1, std::memory_order_release);
    };
    std::thread first([&] { produce(a, 60); });
    std::thread second([&] { produce(b, 61); });
    std::array<unsigned, 2> received{};
    const auto consume = [&] {
        ingress.prepare_block(1);
        unsigned previous = 0;
        for (const auto& event : events) {
            const auto source = static_cast<unsigned>(MidiEvent::byte(event, 1) - 60);
            GRAFITE_CHECK(source < 2 && source >= previous);
            GRAFITE_CHECK(MidiEvent::byte(event, 2) == received[source] % 128);
            ++received[source];
            previous = source;
        }
    };
    while (done.load(std::memory_order_acquire) != 2) {
        consume();
        std::this_thread::yield();
    }
    consume();
    first.join();
    second.join();
    GRAFITE_CHECK(received[0] == count && received[1] == count);
    GRAFITE_CHECK(a.stats().dropped == 0 && b.stats().dropped == 0);
}

void test_domain_ingress()
{
    Fixture first, second;
    const ProcessSpec spec{48000, 8, 4};
    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(second.graph).compile(spec));
    ExecutionDomain domain(std::move(first.graph).compile(spec),
                           std::move(additional));
    const auto* first_out = &domain.event_output_buffer(first.output);
    const auto* second_out = &domain.qualified_event_output_buffer(
        {{2}, second.output}
    );
    // Manual synchronous input access is independent of the ingress.
    auto direct = domain.event_input_buffer(first.input);
    const bool pushed = direct.push(MidiEvent::make(1, 0x90, 60, 2));
    GRAFITE_CHECK(pushed);
    domain.process(2);
    GRAFITE_CHECK(first_out->size() == 1 && second_out->empty());
    domain.clear_event_inputs();
    domain.reset();

    EventIngress ingress(domain);
    auto& q1 = ingress.add_input({{1}, first.input}, 4);
    auto& q2 = ingress.add_input({{2}, second.input}, 4);
    expect_invalid([&] { (void)ingress.add_input({{3}, first.input}, 4); });
    expect_invalid([&] { (void)ingress.add_input({{2}, second.input}, 4); });
    DomainAudioProcessor adapter(domain, {},
        {{{1}, first.audio}, {{2}, second.audio}}, &ingress);
    AudioBuffer a(1, 8), b(1, 8);
    std::array<AudioBufferView, 2> outputs{a.view(), b.view()};
    submit(q1, 1, 4);
    submit(q2, 2, 8);
    adapter.process({}, outputs, 4);
    GRAFITE_CHECK(domain.frame_position() == 4);
    GRAFITE_CHECK(outputs[0](0, 0) == 0 && outputs[0](0, 1) == 4);
    GRAFITE_CHECK(outputs[1](0, 1) == 0 && outputs[1](0, 2) == 8);
    GRAFITE_CHECK(first_out->size() == 1 && (*first_out)[0].frame_offset() == 1);
    GRAFITE_CHECK(second_out->size() == 1 && (*second_out)[0].frame_offset() == 2);
    adapter.process({}, outputs, 3);
    GRAFITE_CHECK(first_out->empty() && second_out->empty());
    GRAFITE_CHECK(outputs[0](0, 0) == 4 && outputs[1](0, 0) == 8);
}

}  // namespace

int main()
{
    test_queue();
    test_spsc();
    test_engine_ingress();
    test_domain_ingress();
    test_merged_ingress();
    test_concurrent_sources();
}
