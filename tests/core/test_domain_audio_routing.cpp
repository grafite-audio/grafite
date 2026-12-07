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

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/core/execution_domain.hpp"
#include "grafite/core/graph.hpp"

namespace {

using namespace grafite;

struct Trace {
    std::array<unsigned, 32> ids{};
    std::array<FrameIndex, 32> positions{};
    std::size_t count = 0;
};

class Gain final : public Node {
public:
    Gain(Trace& trace, unsigned id, Sample gain)
        : trace_(trace), id_(id), gain_(gain),
          input_(add_audio_input(2)),
          external_(add_audio_input(2)),
          output_(add_audio_output(2))
    {
    }

    void process(const ProcessContext& context) noexcept override
    {
        GRAFITE_CHECK(trace_.count < trace_.ids.size());
        trace_.ids[trace_.count] = id_;
        trace_.positions[trace_.count++] = context.frame_position();

        const auto input = context.audio_input(input_);
        const auto external = context.audio_input(external_);
        auto output = context.audio_output(output_);
        for (ChannelCount ch = 0; ch < 2; ++ch) {
            for (FrameCount i = 0; i < context.frames(); ++i) {
                output(ch, i) = gain_ * input(ch, i) + external(ch, i);
            }
        }
    }

    void reset() noexcept override
    {
        ++resets;
    }

    unsigned resets = 0;

private:
    Trace& trace_;
    unsigned id_;
    Sample gain_;
    AudioInputIndex input_;
    AudioInputIndex external_;
    AudioOutputIndex output_;
};

struct Fixture {
    Graph graph;
    GraphAudioInputId input;
    GraphAudioInputId external;
    GraphAudioOutputId output;
    GraphAudioOutputId silent;
    Gain* node;

    Fixture(Trace& trace, unsigned id, Sample gain)
        : input(graph.add_audio_input("In", 2)),
          external(graph.add_audio_input("External", 2)),
          output(graph.add_audio_output("Out", 2)),
          silent(graph.add_audio_output("Silent", 2)),
          node(&graph.add_node<Gain>(trace, id, gain))
    {
        graph.connect(input, *node, AudioInputIndex{0});
        graph.connect(external, *node, AudioInputIndex{1});
        graph.connect(*node, AudioOutputIndex{0}, output);
    }
};

ProcessSpec spec()
{
    return {48000.0, 64, 128};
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

void test_same_block_routing()
{
    Trace trace;
    Fixture a(trace, 1, 0.5F);
    Fixture b(trace, 2, 2.0F);
    Fixture c(trace, 3, 4.0F);
    Fixture d(trace, 4, -1.0F);
    Fixture e(trace, 5, 1.0F);

    auto primary = std::move(a.graph).compile(spec());
    // Internal view cached before ownership transfer, for observation only.
    const ConstAudioBufferView routed = primary.audio_input_buffer(a.input);
    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(b.graph).compile(spec()));
    additional.push_back(std::move(c.graph).compile(spec()));
    additional.push_back(std::move(d.graph).compile(spec()));
    additional.push_back(std::move(e.graph).compile(spec()));

    // 3 -> 2 -> 1, plus fan-out 3 -> 4 and silence 3 -> 5.
    ExecutionDomain domain = [&] {
        const std::array connections{
            DomainAudioConnection{{{2}, b.output}, {{1}, a.input}},
            DomainAudioConnection{{{3}, c.output}, {{4}, d.input}},
            DomainAudioConnection{{{3}, c.output}, {{2}, b.input}},
            DomainAudioConnection{{{3}, c.silent}, {{5}, e.input}}
        };
        return ExecutionDomain(
            std::move(primary), std::move(additional), connections
        );
    }();

    auto source = domain.qualified_audio_input_buffer({{3}, c.input});
    auto external = domain.audio_input_buffer(a.external);
    const auto out_a = domain.audio_output_buffer(a.output);
    const auto out_b = domain.qualified_audio_output_buffer({{2}, b.output});
    const auto out_d = domain.qualified_audio_output_buffer({{4}, d.output});
    const auto out_e = domain.qualified_audio_output_buffer({{5}, e.output});
    expect_invalid([&] { (void)domain.audio_input_buffer(a.input); });
    expect_invalid([&] {
        (void)domain.qualified_audio_input_buffer({{2}, b.input});
    });

    domain.clear_audio_inputs(64);
    source(0, 0) = 1.0F;
    source(1, 63) = -0.5F;
    external(0, 0) = 0.25F;
    domain.process(64);
    GRAFITE_CHECK(domain.frame_position() == 64);
    GRAFITE_CHECK(trace.count == 5);
    const std::array<unsigned, 5> order{3, 2, 1, 4, 5};
    for (std::size_t i = 0; i < order.size(); ++i) {
        GRAFITE_CHECK(trace.ids[i] == order[i]);
        GRAFITE_CHECK(trace.positions[i] == 0);
    }
    GRAFITE_CHECK(out_b(0, 0) == 8.0F);
    GRAFITE_CHECK(routed(0, 0) == 8.0F);
    GRAFITE_CHECK(out_a(0, 0) == 4.25F);
    GRAFITE_CHECK(out_a(1, 63) == -2.0F);
    GRAFITE_CHECK(out_d(0, 0) == -4.0F);
    GRAFITE_CHECK(out_d(1, 63) == 2.0F);
    for (ChannelCount ch = 0; ch < 2; ++ch) {
        for (FrameCount i = 0; i < 64; ++i) {
            GRAFITE_CHECK(out_e(ch, i) == 0.0F);
        }
    }

    // Zero blocks must not run or change the current buffers.
    domain.clear_audio_inputs(0);
    domain.process(0);
    GRAFITE_CHECK(trace.count == 5);
    GRAFITE_CHECK(domain.frame_position() == 64);
    GRAFITE_CHECK(out_a(0, 0) == 4.25F);
    GRAFITE_CHECK(routed(0, 0) == 8.0F);

    ExecutionDomain moved(std::move(domain));
    Graph empty;
    ExecutionDomain destination(std::move(empty).compile(spec()));
    destination = std::move(moved);

    // Every routed sample in the valid region is overwritten this block.
    // No implicit block delay and no stale sample from the previous block.
    destination.clear_audio_inputs(3);
    source(1, 2) = 0.25F;
    destination.process(3);
    GRAFITE_CHECK(destination.frame_position() == 67);
    GRAFITE_CHECK(trace.count == 10);
    for (std::size_t i = 0; i < order.size(); ++i) {
        GRAFITE_CHECK(trace.ids[i + 5] == order[i]);
        GRAFITE_CHECK(trace.positions[i + 5] == 64);
    }
    GRAFITE_CHECK(out_a(0, 0) == 0.0F);
    GRAFITE_CHECK(out_a(1, 2) == 1.0F);
    GRAFITE_CHECK(out_d(1, 2) == -1.0F);
    GRAFITE_CHECK(out_e(1, 2) == 0.0F);
    GRAFITE_CHECK(routed(1, 2) == 2.0F);
    GRAFITE_CHECK(destination.audio_output_buffer(a.output).channel(0) ==
           out_a.channel(0));
    GRAFITE_CHECK(destination.qualified_audio_input_buffer({{3}, c.input})
               .channel(1) == source.channel(1));
    expect_invalid([&] {
        (void)destination.audio_input_buffer(a.input);
    });

    destination.reset();
    GRAFITE_CHECK(destination.frame_position() == 0);
    for (const auto* n : {a.node, b.node, c.node, d.node, e.node}) {
        GRAFITE_CHECK(n->resets == 1);
    }
    destination.clear_audio_inputs(1);
    source(0, 0) = -0.25F;
    destination.process(1);
    GRAFITE_CHECK(out_a(0, 0) == -1.0F);
    GRAFITE_CHECK(out_d(0, 0) == 1.0F);
    GRAFITE_CHECK(destination.frame_position() == 1);
    GRAFITE_CHECK(trace.positions[10] == 0);
}

void test_fan_in_and_fan_out()
{
    Trace trace;
    Fixture a(trace, 1, 1.0F);
    Fixture b(trace, 2, 2.0F);
    Fixture c(trace, 3, -1.0F);
    Fixture d(trace, 4, 1.0F);
    Fixture e(trace, 5, 1.0F);

    auto primary = std::move(a.graph).compile(spec());
    const ConstAudioBufferView routed = primary.audio_input_buffer(a.input);
    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(b.graph).compile(spec()));
    additional.push_back(std::move(c.graph).compile(spec()));
    additional.push_back(std::move(d.graph).compile(spec()));
    additional.push_back(std::move(e.graph).compile(spec()));

    // Diamond with an extra silent contributor and a downstream consumer
    // receiving two independently routed inputs.
    const std::array connections{
        DomainAudioConnection{{{3}, c.output}, {{1}, a.input}},
        DomainAudioConnection{{{4}, d.output}, {{2}, b.input}},
        DomainAudioConnection{{{4}, d.silent}, {{1}, a.input}},
        DomainAudioConnection{{{1}, a.output}, {{5}, e.input}},
        DomainAudioConnection{{{4}, d.output}, {{5}, e.external}},
        DomainAudioConnection{{{4}, d.output}, {{3}, c.input}},
        DomainAudioConnection{{{2}, b.output}, {{1}, a.input}}
    };
    ExecutionDomain domain(
        std::move(primary), std::move(additional), connections
    );
    auto input = domain.qualified_audio_input_buffer({{4}, d.input});
    auto external = domain.audio_input_buffer(a.external);
    const auto out = domain.audio_output_buffer(a.output);
    const auto downstream = domain.qualified_audio_output_buffer(
        {{5}, e.output}
    );
    expect_invalid([&] { (void)domain.audio_input_buffer(a.input); });
    expect_invalid([&] {
        (void)domain.qualified_audio_input_buffer({{1}, a.input});
    });

    domain.clear_audio_inputs(64);
    input(0, 0) = 2.0F;
    input(1, 63) = -0.5F;
    external(0, 0) = 0.25F;
    domain.process(64);
    GRAFITE_CHECK(routed(0, 0) == 2.0F);
    GRAFITE_CHECK(routed(1, 63) == -0.5F);
    GRAFITE_CHECK(out(0, 0) == 2.25F); // No normalization or clipping.
    GRAFITE_CHECK(out(1, 63) == -0.5F);
    GRAFITE_CHECK(downstream(0, 0) == 4.25F);
    GRAFITE_CHECK(downstream(1, 63) == -1.0F);
    const std::array<unsigned, 5> order{4, 2, 3, 1, 5};
    GRAFITE_CHECK(trace.count == order.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        GRAFITE_CHECK(trace.ids[i] == order[i]);
        GRAFITE_CHECK(trace.positions[i] == 0);
    }
    domain.clear_audio_inputs(0);
    domain.process(0);
    GRAFITE_CHECK(domain.frame_position() == 64);
    GRAFITE_CHECK(trace.count == 5);
    GRAFITE_CHECK(routed(0, 0) == 2.0F);

    ExecutionDomain moved(std::move(domain));
    Graph empty;
    ExecutionDomain destination(std::move(empty).compile(spec()));
    destination = std::move(moved);

    // Supply every external sample in the next valid region without
    // clearing routed inputs. The previous mixed samples must not leak.
    for (ChannelCount ch = 0; ch < 2; ++ch) {
        for (FrameCount i = 0; i < 3; ++i) {
            input(ch, i) = 0.0F;
            external(ch, i) = 0.0F;
        }
    }
    input(1, 2) = 0.75F;
    destination.process(3);
    GRAFITE_CHECK(destination.frame_position() == 67);
    GRAFITE_CHECK(routed(0, 0) == 0.0F);
    GRAFITE_CHECK(routed(1, 2) == 0.75F);
    GRAFITE_CHECK(routed(1, 63) == -0.5F); // Outside the valid region.
    GRAFITE_CHECK(downstream(1, 2) == 1.5F);
    GRAFITE_CHECK(trace.count == 10);
    for (std::size_t i = 0; i < order.size(); ++i) {
        GRAFITE_CHECK(trace.ids[i + 5] == order[i]);
        GRAFITE_CHECK(trace.positions[i + 5] == 64);
    }
    GRAFITE_CHECK(destination.audio_output_buffer(a.output).channel(0) ==
           out.channel(0));
    expect_invalid([&] {
        (void)destination.audio_input_buffer(a.input);
    });

    destination.reset();
    GRAFITE_CHECK(destination.frame_position() == 0);
    for (const auto* n : {a.node, b.node, c.node, d.node, e.node}) {
        GRAFITE_CHECK(n->resets == 1);
    }
    destination.clear_audio_inputs(64);
    destination.process(64);
    GRAFITE_CHECK(destination.frame_position() == 64);
    GRAFITE_CHECK(trace.positions[10] == 0);
    for (ChannelCount ch = 0; ch < 2; ++ch) {
        for (FrameCount i = 0; i < 64; ++i) {
            GRAFITE_CHECK(routed(ch, i) == 0.0F);
            GRAFITE_CHECK(out(ch, i) == 0.0F);
            GRAFITE_CHECK(downstream(ch, i) == 0.0F);
        }
    }
}

void test_canonical_accumulation_order()
{
    // All six descriptor permutations must evaluate (large - large) + 1
    // in the same order, rather than losing the unit contribution.
    std::array<unsigned, 3> permutation{0, 1, 2};
    do {
        Trace trace;
        Fixture a(trace, 1, 1.0F);
        Fixture b(trace, 2, 33554432.0F);
        Fixture c(trace, 3, -33554432.0F);
        auto& unit = c.graph.add_node<Gain>(trace, 3, 1.0F);
        const auto second_input = c.graph.add_audio_input("In2", 2);
        const auto second_output = c.graph.add_audio_output("Out2", 2);
        c.graph.connect(second_input, unit, AudioInputIndex{0});
        c.graph.connect(unit, AudioOutputIndex{0}, second_output);

        const std::array canonical{
            DomainAudioConnection{{{2}, b.output}, {{1}, a.input}},
            DomainAudioConnection{{{3}, c.output}, {{1}, a.input}},
            DomainAudioConnection{{{3}, second_output}, {{1}, a.input}}
        };
        const std::array connections{
            canonical[permutation[0]],
            canonical[permutation[1]],
            canonical[permutation[2]]
        };
        std::vector<CompiledGraph> additional;
        additional.push_back(std::move(b.graph).compile(spec()));
        additional.push_back(std::move(c.graph).compile(spec()));
        ExecutionDomain domain(
            std::move(a.graph).compile(spec()),
            std::move(additional), connections
        );
        auto in_b = domain.qualified_audio_input_buffer({{2}, b.input});
        auto in_c = domain.qualified_audio_input_buffer({{3}, c.input});
        auto unit_input = domain.qualified_audio_input_buffer(
            {{3}, second_input}
        );
        domain.clear_audio_inputs(2);
        in_b(0, 0) = 1.0F;
        in_c(0, 0) = 1.0F;
        unit_input(0, 0) = 1.0F;
        in_b(1, 1) = 1.0F;
        in_c(1, 1) = 1.0F;
        domain.process(2);
        const auto out = domain.audio_output_buffer(a.output);
        GRAFITE_CHECK(out(0, 0) == 1.0F);
        GRAFITE_CHECK(out(1, 1) == 0.0F); // Cancellation.
    } while (std::next_permutation(
        permutation.begin(), permutation.end()
    ));
}

void test_invalid_routes_at_construction()
{
    for (unsigned kind = 0; kind < 3; ++kind) {
        Trace trace;
        Fixture a(trace, 1, 1.0F);
        Fixture b(trace, 2, 1.0F);
        std::vector<CompiledGraph> additional;
        additional.push_back(std::move(b.graph).compile(spec()));
        const DomainAudioConnection ab{{{1}, a.output}, {{2}, b.input}};
        DomainAudioConnection second{{{2}, b.output}, {{1}, a.input}};
        if (kind == 1) {
            second = ab;
        } else if (kind == 2) {
            second.destination.graph = {0};
        }
        const std::array connections{ab, second};
        expect_invalid([&] {
            ExecutionDomain domain(
                std::move(a.graph).compile(spec()),
                std::move(additional), connections
            );
        });
        GRAFITE_CHECK(trace.count == 0);
    }
}

void test_empty_routes()
{
    Graph graph;
    ExecutionDomain domain(std::move(graph).compile(spec()), {}, {});
    domain.process(1);
    GRAFITE_CHECK(domain.frame_position() == 1);
}

}  // namespace

int main()
{
    test_same_block_routing();
    test_fan_in_and_fan_out();
    test_canonical_accumulation_order();
    test_invalid_routes_at_construction();
    test_empty_routes();
    return 0;
}
