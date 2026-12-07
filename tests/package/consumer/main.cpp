// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <grafite/core/graph.hpp>
#include <grafite/core/engine.hpp>
#include <grafite/dsp/gain.hpp>
#include <grafite/event/parameter_event.hpp>
#include <grafite/runtime/runtime_definition.hpp>
#include <grafite/io/file_audio_backend.hpp>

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
    std::cout << "grafite external consumer PASS\n";
    return 0;
}
