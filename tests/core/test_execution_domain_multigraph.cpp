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

#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include "grafite/core/execution_domain.hpp"
#include "grafite/core/graph.hpp"

namespace {

using namespace grafite;

static_assert(std::is_nothrow_constructible_v<
              ExecutionDomain, CompiledGraph>);

class TrackingGain final : public Node {
public:
    explicit TrackingGain(Sample gain)
        : gain_(gain),
          input_(add_audio_input(1)),
          output_(add_audio_output(1))
    {
    }

    void process(const ProcessContext& context) noexcept override
    {
        ++calls;
        last_position = context.frame_position();
        last_frames = context.frames();
        const auto input = context.audio_input(input_);
        auto output = context.audio_output(output_);
        for (FrameCount i = 0; i < context.frames(); ++i) {
            output(0, i) = gain_ * input(0, i);
        }
    }

    void reset() noexcept override
    {
        ++resets;
    }

    unsigned calls = 0;
    unsigned resets = 0;
    FrameIndex last_position = 0;
    FrameCount last_frames = 0;

private:
    Sample gain_;
    AudioInputIndex input_;
    AudioOutputIndex output_;
};

ProcessSpec spec()
{
    return {48000.0, 64, 128};
}

struct Fixture {
    Graph graph;
    GraphAudioInputId input;
    GraphAudioOutputId output;
    TrackingGain* node;

    explicit Fixture(Sample gain)
        : input(graph.add_audio_input("In", 1)),
          output(graph.add_audio_output("Out", 1)),
          node(&graph.add_node<TrackingGain>(gain))
    {
        graph.connect(input, *node, AudioInputIndex{0});
        graph.connect(*node, AudioOutputIndex{0}, output);
    }
};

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

void test_independent_graphs()
{
    Fixture a(0.5F);
    Fixture b(2.0F);
    Fixture c(-1.0F);
    GRAFITE_CHECK(a.input.value == b.input.value);
    GRAFITE_CHECK(a.output.value == b.output.value);
    auto other_spec = spec();
    other_spec.max_events_per_port = 32;

    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(b.graph).compile(other_spec));
    additional.push_back(std::move(c.graph).compile(spec()));
    ExecutionDomain domain(
        std::move(a.graph).compile(spec()), std::move(additional)
    );

    GRAFITE_CHECK(domain.graph_count() == 3);
    GRAFITE_CHECK(domain.frame_position() == 0);
    GRAFITE_CHECK(&domain.graph() == &domain.graph(primary_domain_graph_id));
    GRAFITE_CHECK(&domain.graph({2}).node(0) == b.node);
    GRAFITE_CHECK(&domain.graph({3}).node(0) == c.node);
    GRAFITE_CHECK(domain.spec().max_events_per_port == 128);
    GRAFITE_CHECK(domain.graph({2}).spec().max_events_per_port == 32);

    const DomainAudioInputAddress in_a{{1}, a.input};
    const DomainAudioInputAddress in_b{{2}, b.input};
    const DomainAudioInputAddress in_c{{3}, c.input};
    const DomainAudioOutputAddress out_a{{1}, a.output};
    const DomainAudioOutputAddress out_b{{2}, b.output};
    const DomainAudioOutputAddress out_c{{3}, c.output};
    auto ia = domain.qualified_audio_input_buffer(in_a);
    auto ib = domain.qualified_audio_input_buffer(in_b);
    auto ic = domain.qualified_audio_input_buffer(in_c);
    const auto oa = domain.qualified_audio_output_buffer(out_a);
    const auto ob = domain.qualified_audio_output_buffer(out_b);
    const auto oc = domain.qualified_audio_output_buffer(out_c);
    GRAFITE_CHECK(ia.channel(0) != ib.channel(0));
    GRAFITE_CHECK(ib.channel(0) != ic.channel(0));
    GRAFITE_CHECK(domain.audio_input_buffer(a.input).channel(0) ==
           ia.channel(0));
    GRAFITE_CHECK(domain.audio_output_buffer(a.output).channel(0) ==
           oa.channel(0));

    domain.clear_audio_inputs(64);
    ia(0, 0) = 1.0F;
    ib(0, 0) = 1.0F;
    ic(0, 0) = 0.5F;
    domain.process(64);
    GRAFITE_CHECK(domain.frame_position() == 64);
    GRAFITE_CHECK(oa(0, 0) == 0.5F);
    GRAFITE_CHECK(ob(0, 0) == 2.0F);
    GRAFITE_CHECK(oc(0, 0) == -0.5F);

    domain.clear_audio_inputs(16);
    GRAFITE_CHECK(ia(0, 0) == 0.0F);
    GRAFITE_CHECK(ib(0, 0) == 0.0F);
    GRAFITE_CHECK(ic(0, 0) == 0.0F);
    ib(0, 15) = 0.25F;
    domain.process(16);
    domain.clear_audio_inputs(0);
    domain.process(0);
    GRAFITE_CHECK(domain.frame_position() == 80);
    GRAFITE_CHECK(ib(0, 15) == 0.25F);
    GRAFITE_CHECK(ob(0, 15) == 0.5F);
    GRAFITE_CHECK(oa(0, 0) == 0.0F);
    GRAFITE_CHECK(oc(0, 0) == 0.0F);
    for (const auto* n : {a.node, b.node, c.node}) {
        GRAFITE_CHECK(n->calls == 2);
        GRAFITE_CHECK(n->last_position == 64);
        GRAFITE_CHECK(n->last_frames == 16);
    }

    expect_invalid([&] { (void)domain.graph({0}); });
    expect_invalid([&] { (void)domain.graph({4}); });
    expect_invalid([&] {
        (void)domain.graph({std::numeric_limits<std::uint64_t>::max()});
    });
    expect_invalid([&] {
        (void)domain.qualified_audio_input_buffer({{0}, a.input});
    });
    expect_invalid([&] {
        (void)domain.qualified_audio_output_buffer({{4}, b.output});
    });
    expect_invalid([&] {
        (void)domain.qualified_audio_input_buffer({{2}, {0}});
    });
    expect_invalid([&] {
        (void)domain.qualified_audio_output_buffer({{2}, {0}});
    });

    ExecutionDomain moved(std::move(domain));
    GRAFITE_CHECK(moved.frame_position() == 80);
    GRAFITE_CHECK(moved.graph_count() == 3);
    GRAFITE_CHECK(moved.qualified_audio_input_buffer(in_b).channel(0) ==
           ib.channel(0));
    GRAFITE_CHECK(moved.qualified_audio_output_buffer(out_c).channel(0) ==
           oc.channel(0));

    Graph empty;
    ExecutionDomain destination(std::move(empty).compile(spec()));
    destination = std::move(moved);
    GRAFITE_CHECK(destination.graph_count() == 3);
    GRAFITE_CHECK(destination.frame_position() == 80);
    destination.reset();
    GRAFITE_CHECK(destination.frame_position() == 0);
    for (const auto* n : {a.node, b.node, c.node}) {
        GRAFITE_CHECK(n->resets == 1);
    }
    GRAFITE_CHECK(destination.qualified_audio_input_buffer(in_a).channel(0) ==
           ia.channel(0));
    GRAFITE_CHECK(destination.qualified_audio_input_buffer(in_b).channel(0) ==
           ib.channel(0));
    GRAFITE_CHECK(destination.qualified_audio_input_buffer(in_c).channel(0) ==
           ic.channel(0));
    GRAFITE_CHECK(destination.qualified_audio_output_buffer(out_a).channel(0) ==
           oa.channel(0));
    GRAFITE_CHECK(destination.qualified_audio_output_buffer(out_b).channel(0) ==
           ob.channel(0));
    GRAFITE_CHECK(destination.qualified_audio_output_buffer(out_c).channel(0) ==
           oc.channel(0));
    GRAFITE_CHECK(ib(0, 15) == 0.25F);
    destination.clear_audio_inputs(1);
    ic(0, 0) = 0.75F;
    destination.process(1);
    GRAFITE_CHECK(oc(0, 0) == -0.75F);
    GRAFITE_CHECK(destination.frame_position() == 1);
    GRAFITE_CHECK(c.node->last_position == 0);
}

void test_incompatible_specs()
{
    auto check = [](ProcessSpec incompatible) {
        expect_invalid([&] {
            Graph a;
            Graph b;
            std::vector<CompiledGraph> additional;
            additional.push_back(std::move(b).compile(incompatible));
            ExecutionDomain domain(
                std::move(a).compile(spec()), std::move(additional)
            );
        });
    };
    auto rate = spec();
    rate.sample_rate = 44100.0;
    check(rate);
    auto block = spec();
    block.max_block_size = 128;
    check(block);
}

void test_primary_only()
{
    Graph a;
    ExecutionDomain domain(std::move(a).compile(spec()), {});
    GRAFITE_CHECK(domain.graph_count() == 1);
    GRAFITE_CHECK(&domain.graph({1}) == &domain.graph());
    expect_invalid([&] { (void)domain.graph({2}); });
    domain.process(1);
    GRAFITE_CHECK(domain.frame_position() == 1);
}

}  // namespace

int main()
{
    test_independent_graphs();
    test_incompatible_specs();
    test_primary_only();
    return 0;
}
