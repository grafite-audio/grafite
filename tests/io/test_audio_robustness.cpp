// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../support/signal_metrics.hpp"
#include "grafite/core/graph.hpp"
#include "grafite/dsp/gain.hpp"
#include "grafite/io/engine_audio_processor.hpp"
#include "grafite/io/domain_audio_processor.hpp"
#include "grafite/io/audio_ring_buffer.hpp"

#include <array>
#include <limits>
#include <utility>

using namespace grafite;
using namespace grafite::io;

struct Fixture {
    Graph graph;
    GraphAudioInputId input = graph.add_audio_input("In", 2);
    GraphAudioOutputId output = graph.add_audio_output("Out", 2);
    GraphEventInputId control = graph.add_event_input("Gain");

    Fixture()
    {
        auto& gain = graph.add_node<dsp::GainNode>(2, 0.5);
        graph.connect(input, gain, AudioInputIndex{0});
        graph.connect(gain, AudioOutputIndex{0}, output);
        graph.connect(control, gain, EventInputIndex{0});
    }
};

template<class Owner, class Adapter>
void test_adapter(Owner& owner, Adapter& adapter, ProcessingClock& clock,
                  event::ScheduledEventQueue& queue,
                  ConstAudioBufferView graph_output)
{
    AudioBuffer source(2, 8), dest(2, 8);
    for (ChannelCount ch = 0; ch < 2; ++ch)
        for (FrameCount i = 0; i < 8; ++i) source(ch, i) = 2;
    std::array<ConstAudioBufferView, 1> inputs{source.view()};
    std::array<AudioBufferView, 1> outputs{dest.view()};
    adapter.process(inputs, outputs, 8);
    GRAFITE_CHECK(owner.frame_position() == 8);
    GRAFITE_CHECK(graph_output(0, 7) == 1);
    const auto anchor = clock.snapshot();
    GRAFITE_CHECK(anchor && anchor->frame == 0);

    GRAFITE_CHECK(queue.submit(8, event::ParameterEvent::make(
        0, dsp::GainNode::gain_id, 0.25)) == event::SubmitResult::accepted);

    auto fill = [&] {
        for (ChannelCount ch = 0; ch < 2; ++ch)
            for (FrameCount i = 0; i < 8; ++i) dest(ch, i) = 9;
    };
    fill();
    adapter.process(inputs, outputs, 9);
    GRAFITE_CHECK(adapter.invalid_blocks() == 1);
    GRAFITE_CHECK(dest(0, 7) == 0 && dest(1, 7) == 0);
    fill();
    adapter.process({}, outputs, 3);
    GRAFITE_CHECK(dest(0, 2) == 0 && dest(1, 2) == 0 && dest(0, 3) == 9);
    fill();
    const std::array<ConstAudioBufferView, 1> null_input{
        ConstAudioBufferView(nullptr, 2, 8, 8)};
    adapter.process(null_input, outputs, 3);
    GRAFITE_CHECK(dest(1, 2) == 0 && dest(1, 3) == 9);
    fill();
    const std::array<ConstAudioBufferView, 1> bad_stride{
        ConstAudioBufferView(source.channel(0), 2, 8, 1)};
    adapter.process(bad_stride, outputs, 3);
    GRAFITE_CHECK(dest(0, 2) == 0 && dest(0, 3) == 9);
    fill();
    std::array<AudioBufferView, 1> short_output{
        AudioBufferView(dest.channel(0), 2, 2, 8)};
    adapter.process(inputs, short_output, 3);
    GRAFITE_CHECK(dest(0, 1) == 0 && dest(1, 1) == 0 && dest(0, 2) == 9);
    std::array<AudioBufferView, 1> null_output{
        AudioBufferView(nullptr, 2, 8, 8)};
    adapter.process(inputs, null_output, 3);
    adapter.process(inputs, {}, 3);
    GRAFITE_CHECK(adapter.invalid_blocks() == 7);
    adapter.process({}, {}, 0);
    GRAFITE_CHECK(adapter.invalid_blocks() == 7);
    GRAFITE_CHECK(owner.frame_position() == 8);
    GRAFITE_CHECK(clock.snapshot()->host_time == anchor->host_time);
    GRAFITE_CHECK(queue.stats().delivered == 0);
    GRAFITE_CHECK(graph_output(0, 7) == 1);

    // Direct public core entry points also reject oversized requests.
    owner.clear_audio_inputs(9);
    owner.process(9);
    GRAFITE_CHECK(owner.frame_position() == 8);

    fill();
    adapter.process(inputs, outputs, 3);
    GRAFITE_CHECK(owner.frame_position() == 11);
    GRAFITE_CHECK(queue.stats().delivered == 1 && queue.stats().late == 0);
    for (ChannelCount ch = 0; ch < 2; ++ch) {
        GRAFITE_CHECK(dest(ch, 0) == 0.5F && dest(ch, 2) == 0.5F);
        GRAFITE_CHECK(dest(ch, 3) == 9);
        // Current output only covers the processed prefix.
        GRAFITE_CHECK(graph_output(ch, 7) == 1);
    }
    const std::array<Sample, 3> reference{0.5F, 0.5F, 0.5F};
    const auto error = test::error_metrics(
        std::span<const Sample>(dest.channel(0), 3), reference);
    GRAFITE_CHECK(error.nonfinite_pairs == 0 && error.max_absolute == 0);
}

int main()
{
    for (bool domain_mode : {false, true}) {
        Fixture f;
        auto graph = std::move(f.graph).compile({48000, 8, 8});
        ProcessingClock clock(48000);
        if (domain_mode) {
            ExecutionDomain domain(std::move(graph));
            EventIngress ingress(domain);
            ingress.attach_clock(clock);
            auto& queue = ingress.add_input({primary_domain_graph_id, f.control}, 8);
            DomainAudioProcessor adapter(domain,
                {{primary_domain_graph_id, f.input}},
                {{primary_domain_graph_id, f.output}}, &ingress);
            test_adapter(domain, adapter, clock, queue,
                         domain.audio_output_buffer(f.output));
        } else {
            Engine engine(std::move(graph));
            EventIngress ingress(engine);
            ingress.attach_clock(clock);
            auto& queue = ingress.add_input(f.control, 8);
            EngineAudioProcessor adapter(engine, {f.input}, {f.output}, &ingress);
            test_adapter(engine, adapter, clock, queue,
                         engine.audio_output_buffer(f.output));
        }
    }

    AudioBuffer storage(2, 4);
    AudioRingBuffer ring(2, 8);
    GRAFITE_CHECK(ring.write({nullptr, 2, 4, 4}, 4) == 0);
    GRAFITE_CHECK(ring.write(storage.view(), 4) == 4);
    GRAFITE_CHECK(ring.read({nullptr, 2, 4, 4}, 4) == 0);
    GRAFITE_CHECK(ring.available_read() == 4);
    GRAFITE_CHECK(ring.read(storage.view(), 4) == 4);
    bool overflow = false;
    try {
        AudioBuffer bad(2, std::numeric_limits<FrameCount>::max());
    } catch (const std::length_error&) { overflow = true; }
    GRAFITE_CHECK(overflow);
}
