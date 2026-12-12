// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include <grafite/core/engine.hpp>
#include <grafite/core/graph.hpp>
#include <grafite/dsp/gain.hpp>

int main()
{
    using namespace grafite;
    Graph graph;
    auto input = graph.add_audio_input("in", 1);
    auto output = graph.add_audio_output("out", 1);
    auto& gain = graph.add_node<dsp::GainNode>(1, 0.5);
    graph.connect(input, gain, AudioInputIndex{0});
    graph.connect(gain, AudioOutputIndex{0}, output);
    Engine engine(std::move(graph).compile({48000, 8, 8}));
    engine.audio_input_buffer(input)(0, 0) = 2;
    engine.process(1);
    return engine.audio_output_buffer(output)(0, 0) == 1 ? 0 : 1;
}
