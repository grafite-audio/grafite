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
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <thread>
#include <utility>

#include "grafite/core/graph.hpp"
#include "grafite/io/engine_audio_processor.hpp"
#include "grafite/io/timed_midi_input.hpp"
#include "grafite/io/domain_audio_processor.hpp"
#include "grafite/io/planar_output_renderer.hpp"
#include "grafite/io/processing_profiler.hpp"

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

void test_absolute_midi()
{
    ProcessingClock clock(48000);
    ScheduledEventQueue queue(2);
    TimedMidiInput input(clock, queue, 128);
    const std::array<std::uint8_t, 3> note{0x90, 69, 100};
    const std::array<std::uint8_t, 3> invalid{0x90, 69, 128};
    GRAFITE_CHECK(!queue.producer_watermark());
    GRAFITE_CHECK(input.submit_frame(100, invalid) == MidiSubmitResult::invalid_message);
    GRAFITE_CHECK(!queue.producer_watermark());
    GRAFITE_CHECK(input.submit_frame(100, note) == MidiSubmitResult::accepted);
    GRAFITE_CHECK(input.submit_frame(99, note) == MidiSubmitResult::out_of_order);
    GRAFITE_CHECK(input.submit_frame(101, note) == MidiSubmitResult::accepted);
    GRAFITE_CHECK(input.submit_frame(102, note) == MidiSubmitResult::full);
    GRAFITE_CHECK(queue.producer_watermark() == 101);
    GRAFITE_CHECK(queue.discard_pending() == 2);
    GRAFITE_CHECK(queue.producer_watermark() == 101);
    GRAFITE_CHECK(input.submit_frame(100, note) == MidiSubmitResult::out_of_order);
    queue.reset();
    GRAFITE_CHECK(!queue.producer_watermark());
}

void test_mapping()
{
    expect_invalid([] { ProcessingClock bad(0); });
    expect_invalid([] {
        ProcessingClock bad(std::numeric_limits<double>::infinity());
    });
    ProcessingClock clock(48000);
    GRAFITE_CHECK(!clock.snapshot());
    clock.publish(1000000000, 48000);
    const auto anchor = clock.snapshot();
    GRAFITE_CHECK(anchor && anchor->frame == 48000);
    GRAFITE_CHECK(anchor->host_time == 1000000000);
    GRAFITE_CHECK(clock.map(*anchor, 1001000000, 128) == 48176);
    GRAFITE_CHECK(clock.map(*anchor, 999000000, 128) == 48080);
    GRAFITE_CHECK(clock.map(*anchor, 999000000, 0) == 47952);
    GRAFITE_CHECK(clock.map(*anchor, 1000010000, 0) == 48000);
    GRAFITE_CHECK(clock.map(*anchor, 1000011000, 0) == 48001);
    GRAFITE_CHECK(!clock.map(*anchor, 1001000000, 0, 999999));
    GRAFITE_CHECK(!clock.map({0, 0}, -1000000, 0));
    GRAFITE_CHECK(clock.map({0, 0}, -1000000, 48) == 0);
    constexpr auto max = std::numeric_limits<FrameIndex>::max();
    GRAFITE_CHECK(clock.map({0, max}, 0, 0) == max);
    GRAFITE_CHECK(!clock.map({0, max}, 0, 1));
    GRAFITE_CHECK(!clock.map({0, max}, 1000000, 0));
    GRAFITE_CHECK(!clock.map({std::numeric_limits<HostTime>::min(), 0},
                      std::numeric_limits<HostTime>::max(), 0));
    clock.reset();
    GRAFITE_CHECK(!clock.snapshot());
}

void test_concurrent_snapshots()
{
    ProcessingClock clock(48000);
    std::atomic<bool> done{false};
    constexpr FrameIndex count = 50000;
    std::thread writer([&] {
        for (FrameIndex i = 1; i <= count; ++i) {
            clock.publish(static_cast<HostTime>(i * 3), i);
        }
        done.store(true, std::memory_order_release);
    });
    FrameIndex previous = 0;
    while (!done.load(std::memory_order_acquire)) {
        if (const auto anchor = clock.snapshot()) {
            GRAFITE_CHECK(anchor->host_time == static_cast<HostTime>(anchor->frame * 3));
            GRAFITE_CHECK(anchor->frame >= previous);
            previous = anchor->frame;
        }
    }
    writer.join();
    const auto final = clock.snapshot();
    GRAFITE_CHECK(final && final->frame == count);
    GRAFITE_CHECK(final->host_time == static_cast<HostTime>(count * 3));
}

void test_midi()
{
    ProcessingClock clock(48000);
    ScheduledEventQueue queue(3);
    TimedMidiInput midi(clock, queue, 48);
    const std::array<std::uint8_t, 3> note{0x91, 60, 100};
    const std::array<std::uint8_t, 2> program{0xc1, 7};
    const std::array<std::uint8_t, 1> realtime{0xf8};
    const std::array<std::uint8_t, 2> malformed{0x90, 60};
    const std::array<std::uint8_t, 3> bad_data{0x90, 0x80, 1};
    const std::array<std::uint8_t, 1> sysex{0xf0};
    const auto check = [&](HostTime t, auto bytes, MidiSubmitResult expected) {
        const auto result = midi.submit(t, bytes);
        GRAFITE_CHECK(result == expected);
        (void)result;
    };
    check(0, note, MidiSubmitResult::clock_unavailable);
    check(0, malformed, MidiSubmitResult::invalid_message);
    check(0, bad_data, MidiSubmitResult::invalid_message);
    check(0, sysex, MidiSubmitResult::invalid_message);
    clock.publish(0, 100);
    check(2000000000, note, MidiSubmitResult::timestamp_out_of_range);
    check(0, note, MidiSubmitResult::accepted);
    check(0, program, MidiSubmitResult::accepted);
    check(1000000, realtime, MidiSubmitResult::accepted);
    check(1000000, note, MidiSubmitResult::full);
    check(0, note, MidiSubmitResult::out_of_order);
    EventBuffer buffer(3);
    queue.drain(148, 48, buffer.view());
    GRAFITE_CHECK(buffer.size() == 2);
    GRAFITE_CHECK(buffer[0].frame_offset() == 0 && buffer[1].frame_offset() == 0);
    GRAFITE_CHECK(MidiEvent::size(buffer[0]) == 3 && MidiEvent::byte(buffer[0], 0) == 0x91);
    GRAFITE_CHECK(MidiEvent::size(buffer[1]) == 2 && MidiEvent::byte(buffer[1], 1) == 7);
    queue.drain(196, 1, buffer.view());
    GRAFITE_CHECK(buffer.size() == 1 && MidiEvent::byte(buffer[0], 0) == 0xf8);
    GRAFITE_CHECK(buffer[0].frame_offset() == 0);
}

// The ALSA PCM worker can publish a new anchor after a scheduling
// pause. Monotonic receipt time does not imply monotonic mapped frames.
void test_arrival_order()
{
    ProcessingClock clock(48000);
    ScheduledEventQueue queue(2);
    TimedMidiInput midi(clock, queue, 48);
    const std::array<std::uint8_t, 3> on{0x90, 84, 126};
    const std::array<std::uint8_t, 3> off{0x90, 84, 0};
    FrameIndex adjustment = 99;
    auto require = [](bool ok) {
        if (!ok) throw std::runtime_error("Arrival-order regression");
    };
    clock.publish(0, 100);
    require(midi.submit_arrival(10000000, on, adjustment) ==
            MidiSubmitResult::accepted && adjustment == 0);
    // Previous estimate 628; new estimate 276 despite later arrival.
    clock.publish(11000000, 228);
    require(midi.submit(11000000, off) == MidiSubmitResult::out_of_order);
    require(midi.submit_arrival(11000000, off, adjustment) ==
            MidiSubmitResult::accepted && adjustment == 352);
    require(midi.submit_arrival(12000000, on, adjustment) ==
            MidiSubmitResult::full && adjustment == 0);
    EventBuffer buffer(2);
    queue.drain(628, 1, buffer.view());
    require(buffer.size() == 2 && queue.stats().late == 0 &&
            MidiEvent::byte(buffer[0], 2) == 126 &&
            MidiEvent::byte(buffer[1], 2) == 0 &&
            buffer[0].frame_offset() == 0 &&
            buffer[1].frame_offset() == 0);
    // Rejection does not change watermark; resetting queue resets floor.
    queue.reset();
    clock.publish(12000000, 256);
    require(midi.submit_arrival(12000000, on, adjustment) ==
            MidiSubmitResult::accepted && adjustment == 0);
    queue.drain(304, 1, buffer.view());
    require(buffer.size() == 1 && buffer[0].frame_offset() == 0);
}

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

void test_ingress()
{
    Graph graph;
    auto input = graph.add_event_input("midi in");
    auto output = graph.add_event_output("midi out");
    auto& node = graph.add_node<Relay>();
    graph.connect(input, node, EventInputIndex{0});
    graph.connect(node, EventOutputIndex{0}, output);
    Engine engine(std::move(graph).compile({48000, 8, 8}));
    ProcessingClock clock(48000), wrong(44100);
    EventIngress ingress(engine);
    expect_invalid([&] { ingress.attach_clock(wrong); });
    ingress.attach_clock(clock);
    expect_invalid([&] { ingress.attach_clock(clock); });
    auto& queue = ingress.add_input(input, 8);
    TimedMidiInput midi(clock, queue, 4);
    const auto& events = engine.event_output_buffer(output);
    ingress.prepare_block(0, 1000000000);
    GRAFITE_CHECK(!clock.snapshot());
    ingress.prepare_block(4, 1000000000);
    engine.process(4);
    GRAFITE_CHECK(clock.snapshot()->frame == 0);
    const std::array<std::uint8_t, 3> note{0x90, 60, 100};
    // 41667 ns -> two samples, plus four frames of lead -> frame 6.
    const auto result = midi.submit(1000041667, note);
    GRAFITE_CHECK(result == MidiSubmitResult::accepted);
    ingress.prepare_block(3, 1000083333);
    engine.process(3);
    GRAFITE_CHECK(events.size() == 1 && events[0].frame_offset() == 2);
    GRAFITE_CHECK(MidiEvent::byte(events[0], 1) == 60);
    GRAFITE_CHECK(clock.snapshot()->frame == 4);
    ingress.prepare_block(0, 2000000000);
    GRAFITE_CHECK(clock.snapshot()->host_time == 1000083333);
    ingress.reset();
    engine.reset();
    GRAFITE_CHECK(!clock.snapshot());
    // Existing adapter automatically publishes an opt-in steady-clock
    // observation, without changing its audio/backend signature.
    EngineAudioProcessor adapter(engine, {}, {}, &ingress);
    adapter.process({}, {}, 3);
    GRAFITE_CHECK(clock.snapshot() && clock.snapshot()->frame == 0);
    adapter.process({}, {}, 2);
    GRAFITE_CHECK(clock.snapshot()->frame == 3 && engine.frame_position() == 5);
}


// Observe the clock from inside each real DSP subblock and verify that
// event draining still uses the advancing DSP frame, not the batch start.
class ClockObserver final : public Node {
public:
    explicit ClockObserver(const ProcessingClock& clock) : clock_(clock)
    {
        (void)add_event_input();
        (void)add_audio_output(1);
    }

    void process(const ProcessContext& context) noexcept override
    {
        anchors[calls] = clock_.snapshot();
        positions[calls++] = context.frame_position();
        auto out = context.audio_output(AudioOutputIndex{0});
        for (FrameCount i = 0; i < context.frames(); ++i) out(0, i) = 0;
        for (const auto& event : context.event_input(EventInputIndex{0}))
            out(0, event.frame_offset()) = MidiEvent::byte(event, 2);
    }

    const ProcessingClock& clock_;
    std::array<std::optional<ProcessingClockAnchor>, 8> anchors{};
    std::array<FrameIndex, 8> positions{};
    std::size_t calls = 0;
};

template<class Owner, class Adapter>
void check_batch(Owner& owner, Adapter& adapter, ProcessingClock& clock,
                 ScheduledEventQueue& queue, ClockObserver& node)
{
    ProcessingProfiler profiler(48000, 8);
    ProfiledAudioProcessor wrapped(adapter, profiler);
    AudioBuffer scratch(1, 4);
    PlanarOutputRenderer renderer(wrapped, scratch);
    std::array<Sample, 12> data{};
    std::array<Sample*, 1> channels{data.data()};
    GRAFITE_CHECK(queue.submit(6, MidiEvent::make(0, 0x90, 60, 9)) ==
                  SubmitResult::accepted);
    GRAFITE_CHECK(renderer.render(channels, 10, 1000000000));
    GRAFITE_CHECK(node.calls == 3 && owner.frame_position() == 10);
    for (std::size_t i = 0; i < 3; ++i) {
        GRAFITE_CHECK(node.anchors[i]);
        GRAFITE_CHECK(node.anchors[i]->frame == 0);
        GRAFITE_CHECK(node.anchors[i]->host_time == 1000000000);
        GRAFITE_CHECK(node.positions[i] == 4 * i);
    }
    GRAFITE_CHECK(data[6] == 9 && data[5] == 0 && data[7] == 0);
    GRAFITE_CHECK(queue.stats().delivered == 1 && queue.stats().late == 0);
    GRAFITE_CHECK(renderer.render(channels, 0, 2000000000));
    std::array<Sample*, 1> invalid{nullptr};
    GRAFITE_CHECK(!renderer.render(invalid, 2, 2000000000));
    GRAFITE_CHECK(clock.snapshot()->frame == 0);
    GRAFITE_CHECK(renderer.render(channels, 2, 1000208333));
    GRAFITE_CHECK(clock.snapshot()->frame == 10);
    GRAFITE_CHECK(clock.snapshot()->host_time == 1000208333);
    GRAFITE_CHECK(node.anchors[3]->frame == 10);
    GRAFITE_CHECK(owner.frame_position() == 12);
    // Standalone processing resumes per-block observations.
    std::array<AudioBufferView, 1> outputs{scratch.view()};
    adapter.process({}, outputs, 1);
    GRAFITE_CHECK(clock.snapshot()->frame == 12);
    GRAFITE_CHECK(owner.frame_position() == 13);
}

void test_render_batch()
{
    for (bool multi : {false, true}) {
        ProcessingClock clock(48000);
        Graph graph;
        const auto midi = graph.add_event_input("MIDI");
        const auto audio = graph.add_audio_output("Audio", 1);
        auto& node = graph.add_node<ClockObserver>(clock);
        graph.connect(midi, node, EventInputIndex{0});
        graph.connect(node, AudioOutputIndex{0}, audio);
        auto compiled = std::move(graph).compile({48000, 4, 8});
        if (multi) {
            ExecutionDomain domain(std::move(compiled));
            EventIngress ingress(domain);
            ingress.attach_clock(clock);
            auto& queue = ingress.add_input({primary_domain_graph_id, midi}, 8);
            DomainAudioProcessor adapter(domain, {},
                {{primary_domain_graph_id, audio}}, &ingress);
            check_batch(domain, adapter, clock, queue, node);
        } else {
            Engine engine(std::move(compiled));
            EventIngress ingress(engine);
            ingress.attach_clock(clock);
            auto& queue = ingress.add_input(midi, 8);
            EngineAudioProcessor adapter(engine, {}, {audio}, &ingress);
            check_batch(engine, adapter, clock, queue, node);
        }
    }
}

}  // namespace

int main()
{
    test_mapping();
    test_absolute_midi();
    test_concurrent_snapshots();
    test_midi();
    test_arrival_order();
    test_ingress();
    test_render_batch();
}
