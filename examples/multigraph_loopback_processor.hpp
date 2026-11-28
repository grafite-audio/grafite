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

#ifndef GRAFITE_EXAMPLES_MULTIGRAPH_LOOPBACK_PROCESSOR_HPP
#define GRAFITE_EXAMPLES_MULTIGRAPH_LOOPBACK_PROCESSOR_HPP

#include <array>
#include <utility>
#include <vector>

#include "grafite/core/execution_domain.hpp"
#include "grafite/core/graph.hpp"
#include "wav_gain_processor.hpp"

namespace grafite::examples {

/// The connected loopback topology and its externally accessible buses.
struct MultigraphLoopback {
    ExecutionDomain domain;
    DomainAudioInputAddress input;
    DomainAudioOutputAddress output;
};

/// Builds a stereo diamond with the monograph loopback's nominal gain.
/// Registration is deliberately not topological: 4 -> (2, 3) -> 1.
/// Each branch contributes to the same master input in the current block.
inline MultigraphLoopback make_multigraph_loopback(
    ProcessSpec spec, Sample master_gain = 0.02F
)
{
    struct Stage {
        Graph graph;
        GraphAudioInputId input;
        GraphAudioOutputId output;

        explicit Stage(Sample gain)
            : input(graph.add_audio_input("In", 2)),
              output(graph.add_audio_output("Out", 2))
        {
            auto& node = graph.add_node<GainNode>(2, gain);
            graph.connect(input, node, AudioInputIndex{0});
            graph.connect(node, AudioOutputIndex{0}, output);
        }
    };

    Stage master(master_gain);
    Stage left(0.25F);
    Stage right(0.75F);
    Stage source(1.0F);

    const std::array connections{
        DomainAudioConnection{{{3}, right.output}, {{1}, master.input}},
        DomainAudioConnection{{{4}, source.output}, {{2}, left.input}},
        DomainAudioConnection{{{2}, left.output}, {{1}, master.input}},
        DomainAudioConnection{{{4}, source.output}, {{3}, right.input}}
    };
    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(left.graph).compile(spec));
    additional.push_back(std::move(right.graph).compile(spec));
    additional.push_back(std::move(source.graph).compile(spec));

    return {
        ExecutionDomain(
            std::move(master.graph).compile(spec),
            std::move(additional), connections
        ),
        {{4}, source.input},
        {{1}, master.output}
    };
}

}  // namespace grafite::examples

#endif  // GRAFITE_EXAMPLES_MULTIGRAPH_LOOPBACK_PROCESSOR_HPP
