// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

#include "grafite/core/domain_execution_plan.hpp"
#include "grafite/core/graph.hpp"
#include "grafite/dsp/builtin_modules.hpp"
#include "grafite/runtime/runtime_definition.hpp"

namespace {
using namespace grafite;
constexpr ProcessSpec spec{48000, 64, 16};

template<class F>
void rejects(F f)
{
    bool rejected = false;
    try { f(); } catch (const std::invalid_argument&) { rejected = true; }
    GRAFITE_CHECK(rejected);
}

class Mix final : public Node {
public:
    Mix(ChannelCount channels, Sample gain)
        : gain_(gain), in_(add_audio_input(channels)),
          feedback_(add_audio_input(channels)), out_(add_audio_output(channels)) {}
    void process(const ProcessContext& context) noexcept override
    {
        const auto in = context.audio_input(in_);
        const auto feedback = context.audio_input(feedback_);
        const auto out = context.audio_output(out_);
        for (ChannelCount ch = 0; ch < out.channels(); ++ch)
            for (FrameCount i = 0; i < context.frames(); ++i)
                out(ch, i) = in(ch, i) + gain_ * feedback(ch, i);
        ++calls;
        last_frame = context.frame_position();
    }
    unsigned calls = 0;
    FrameIndex last_frame = 0;
private:
    Sample gain_;
    AudioInputIndex in_, feedback_;
    AudioOutputIndex out_;
};

struct Fixture {
    Graph graph;
    GraphAudioInputId input, feedback;
    GraphAudioOutputId output;
    Mix* node;
    explicit Fixture(Sample gain = 1, ChannelCount channels = 2)
        : input(graph.add_audio_input("in", channels)),
          feedback(graph.add_audio_input("feedback", channels)),
          output(graph.add_audio_output("out", channels)),
          node(&graph.add_node<Mix>(channels, gain))
    {
        graph.connect(input, *node, AudioInputIndex{0});
        graph.connect(feedback, *node, AudioInputIndex{1});
        graph.connect(*node, AudioOutputIndex{0}, output);
    }
};

constexpr FrameCount delay = 79; // deliberately not a multiple of max block
constexpr FrameCount total = delay * 12 + 23;
using Signal = std::array<std::array<Sample, total>, 2>;

Signal feedback_render(std::span<const FrameCount> blocks, bool across_graphs,
                       FrameCount maximum = 64)
{
    const ProcessSpec processing{48000, maximum, 16};
    Fixture a(0.5F), b;
    std::vector<CompiledGraph> additional;
    std::vector<DomainAudioConnection> instant;
    if (across_graphs) {
        additional.push_back(std::move(b.graph).compile(processing));
        instant.push_back({{{1}, a.output}, {{2}, b.input}});
    }
    const std::array delayed{DomainDelayedAudioConnection{
        across_graphs ? DomainAudioOutputAddress{{2}, b.output} :
                        DomainAudioOutputAddress{{1}, a.output},
        {{1}, a.feedback}, delay}};
    ExecutionDomain domain(std::move(a.graph).compile(processing),
                           std::move(additional), instant, delayed);
    const auto input = domain.audio_input_buffer(a.input);
    const auto output = domain.audio_output_buffer(a.output);
    rejects([&] { (void)domain.audio_input_buffer(a.feedback); });
    const auto order = compile_domain_execution_order(domain, instant);
    GRAFITE_CHECK(order.size() == (across_graphs ? 2 : 1));
    GRAFITE_CHECK(order[0].value == 1);

    // Check move construction/assignment with prebound delayed scratch.
    ExecutionDomain moved(std::move(domain));
    Graph empty;
    ExecutionDomain active(std::move(empty).compile(processing));
    active = std::move(moved);

    Signal result{}, reference{};
    for (FrameCount pos = 0, block = 0; pos < total; ++block) {
        const auto frames = std::min(blocks[block % blocks.size()], total - pos);
        for (ChannelCount ch = 0; ch < 2; ++ch) {
            for (FrameCount i = 0; i < frames; ++i) {
                const auto n = pos + i;
                input(ch, i) = (ch == 0 && n == 0) ? 1.0F :
                    (ch == 1 && n == 61) ? -0.5F : 0.0F;
                reference[ch][n] = input(ch, i) +
                    (n >= delay ? 0.5F * reference[ch][n - delay] : 0.0F);
            }
        }
        const auto before = output(0, 0);
        const auto calls = a.node->calls;
        active.process(0);
        active.process(maximum + 1);
        GRAFITE_CHECK(active.frame_position() == pos && a.node->calls == calls);
        GRAFITE_CHECK(output(0, 0) == before);
        active.process(frames);
        GRAFITE_CHECK(a.node->last_frame == pos && a.node->calls == calls + 1);
        if (across_graphs)
            GRAFITE_CHECK(b.node->last_frame == pos && b.node->calls == calls + 1);
        for (ChannelCount ch = 0; ch < 2; ++ch)
            for (FrameCount i = 0; i < frames; ++i) {
                const auto value = output(ch, i);
                GRAFITE_CHECK(std::isfinite(value) && value == reference[ch][pos + i]);
                result[ch][pos + i] = value;
            }
        pos += frames;
    }
    GRAFITE_CHECK(active.frame_position() == total);

    // A quiescent reset clears history even with the cursor mid-ring.
    active.reset();
    GRAFITE_CHECK(active.frame_position() == 0);
    for (FrameCount i = 0; i < 2 * delay / maximum + 2; ++i) {
        active.clear_audio_inputs(maximum);
        active.process(maximum);
        for (ChannelCount ch = 0; ch < 2; ++ch)
            for (FrameCount j = 0; j < maximum; ++j)
                GRAFITE_CHECK(output(ch, j) == 0);
    }
    return result;
}

void exact_feedback()
{
    const std::array<FrameCount, 1> fixed{64}, one{1};
    const std::array<FrameCount, 6> variable{17, 64, 1, 23, 3, 41};
    const auto expected = feedback_render(fixed, false);
    GRAFITE_CHECK(feedback_render(variable, false) == expected);
    GRAFITE_CHECK(feedback_render(one, false) == expected);
    GRAFITE_CHECK(feedback_render(fixed, true) == expected);
    GRAFITE_CHECK(feedback_render(variable, true) == expected);
    GRAFITE_CHECK(feedback_render(one, true) == expected);
    const std::array<FrameCount, 3> smaller{16, 3, 7};
    GRAFITE_CHECK(feedback_render(smaller, false, 16) == expected);
    GRAFITE_CHECK(feedback_render(smaller, true, 16) == expected);
    GRAFITE_CHECK(expected[0][0] == 1 && expected[0][delay] == 0.5F &&
                  expected[0][delay * 2] == 0.25F);
    GRAFITE_CHECK(expected[1][61 + delay] == -0.25F);
    std::cout << "delayed_route_delay_frames=" << delay
              << " feedback_echo_1=" << expected[0][delay]
              << " feedback_echo_2=" << expected[0][2 * delay]
              << " partition_max_error=0\n";
}

void mixed_fan_in()
{
    for (bool reverse : {false, true}) {
        Fixture sink, a, b, c, d;
        std::vector<CompiledGraph> additional;
        for (auto* f : {&a, &b, &c, &d})
            additional.push_back(std::move(f->graph).compile(spec));
        std::array instant{
            DomainAudioConnection{{{2}, a.output}, {{1}, sink.feedback}},
            DomainAudioConnection{{{3}, b.output}, {{1}, sink.feedback}}
        };
        std::array delayed{
            DomainDelayedAudioConnection{{{4}, c.output}, {{1}, sink.feedback}, 64},
            DomainDelayedAudioConnection{{{5}, d.output}, {{1}, sink.feedback}, 64},
            // A second destination port and fan-out from the same source.
            DomainDelayedAudioConnection{{{4}, c.output}, {{1}, sink.input}, 65}
        };
        if (reverse) {
            std::reverse(instant.begin(), instant.end());
            std::reverse(delayed.begin(), delayed.end());
        }
        ExecutionDomain domain(std::move(sink.graph).compile(spec),
                               std::move(additional), instant, delayed);
        const auto in_a = domain.qualified_audio_input_buffer({{2}, a.input});
        const auto in_b = domain.qualified_audio_input_buffer({{3}, b.input});
        const auto in_c = domain.qualified_audio_input_buffer({{4}, c.input});
        const auto in_d = domain.qualified_audio_input_buffer({{5}, d.input});
        const auto out = domain.audio_output_buffer(sink.output);
        rejects([&] { (void)domain.audio_input_buffer(sink.input); });
        rejects([&] { (void)domain.audio_input_buffer(sink.feedback); });
        for (unsigned block = 0; block < 3; ++block) {
            domain.clear_audio_inputs(64);
            for (ChannelCount ch = 0; ch < 2; ++ch)
                for (FrameCount i = 0; i < 64; ++i) {
                    in_a(ch, i) = 33554432.0F;
                    in_b(ch, i) = -33554432.0F;
                    in_c(ch, i) = 1;
                    in_d(ch, i) = 2;
                }
            domain.process(64);
            for (ChannelCount ch = 0; ch < 2; ++ch)
                for (FrameCount i = 0; i < 64; ++i) {
                    const auto n = static_cast<FrameCount>(block) * 64 + i;
                    GRAFITE_CHECK(out(ch, i) == (n >= 64 ? 3.0F : 0.0F) +
                                                  (n >= 65 ? 1.0F : 0.0F));
                }
        }
    }
}

void invalid_routes()
{
    for (unsigned kind = 0; kind < 11; ++kind) {
        Fixture a, b(1, kind == 4 ? 1 : 2);
        std::vector<CompiledGraph> additional;
        additional.push_back(std::move(b.graph).compile(spec));
        DomainDelayedAudioConnection route{{{1}, a.output}, {{2}, b.input}, 64};
        std::vector<DomainAudioConnection> immediate;
        switch (kind) {
        case 0: route.delay_frames = 0; break;
        case 1: route.delay_frames = 63; break;
        case 2: route.source.graph = {0}; break;
        case 3: route.destination.port = {0}; break;
        case 4: break; // width mismatch
        case 5: route.delay_frames = std::numeric_limits<FrameCount>::max(); break;
        case 6: immediate.push_back({route.source, route.destination}); break;
        case 7: // instantaneous cycle is still invalid
            immediate.push_back({{{1}, a.output}, {{2}, b.feedback}});
            immediate.push_back({{{2}, b.output}, {{1}, a.input}});
            break;
        case 8: route.source.port = {a.input.value}; break;
        case 9: route.delay_frames = 300000; break;
        case 10: break;
        }
        std::vector<DomainDelayedAudioConnection> delayed{route};
        if (kind == 9) delayed.push_back({{{2}, b.output}, {{1}, a.input}, 300000});
        if (kind == 10) delayed.resize(max_domain_delayed_connections + 1, route);
        rejects([&] {
            ExecutionDomain domain(std::move(a.graph).compile(spec),
                                   std::move(additional), immediate, delayed);
        });
    }
    Fixture a;
    const std::array duplicates{
        DomainDelayedAudioConnection{{{1}, a.output}, {{1}, a.input}, 64},
        DomainDelayedAudioConnection{{{1}, a.output}, {{1}, a.input}, 65}
    };
    rejects([&] {
        ExecutionDomain domain(std::move(a.graph).compile(spec), {}, {}, duplicates);
    });
}

void raw_transport()
{
    // The primitive is a transport, not a limiter or nonfinite sanitizer.
    Fixture source, sink;
    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(sink.graph).compile(spec));
    const std::array delayed{
        DomainDelayedAudioConnection{{{1}, source.output}, {{2}, sink.input}, 64}};
    ExecutionDomain domain(std::move(source.graph).compile(spec),
                           std::move(additional), {}, delayed);
    const auto input = domain.audio_input_buffer(source.input);
    const auto out = domain.qualified_audio_output_buffer({{2}, sink.output});
    domain.clear_audio_inputs(64);
    input(0, 0) = std::numeric_limits<Sample>::infinity();
    input(1, 7) = std::numeric_limits<Sample>::quiet_NaN();
    domain.process(64);
    GRAFITE_CHECK(out(0, 0) == 0 && out(1, 7) == 0);
    domain.clear_audio_inputs(64);
    domain.process(64);
    GRAFITE_CHECK(std::isinf(out(0, 0)) && std::isnan(out(1, 7)));
    domain.reset();
    domain.clear_audio_inputs(64);
    domain.process(64);
    GRAFITE_CHECK(out(0, 0) == 0 && out(1, 7) == 0);
}

void typed_builder()
{
    GraphDefinition graph;
    graph.nodes = {{"gain", "grafite.gain", {{"initial_gain", 1.0}}}};
    graph.audio_inputs = {{"in", 1}};
    graph.audio_outputs = {{"out", 1}};
    graph.audio_input_connections = {{"in", {"gain", {0}}}};
    graph.audio_output_connections = {{{"gain", {0}}, "out"}};
    runtime::RuntimeDefinition definition;
    definition.domain.graphs = {{"sink", graph}, {"source", graph}};
    definition.domain.delayed_audio_connections = {
        {{"source", "out"}, {"sink", "in"}, 11}};
    definition.audio_inputs = {{"source", "in"}};
    definition.audio_outputs = {{"sink", "out"}};
    ModuleRegistry registry;
    dsp::register_builtin_modules(registry);
    const runtime::RuntimeBuilder builder(registry);
    auto built = builder.build(definition, {48000, 8, 8});
    AudioBuffer in(1, 8), out(1, 8);
    const std::array<ConstAudioBufferView, 1> inputs{in.view()};
    std::array<AudioBufferView, 1> outputs{out.view()};
    in(0, 0) = 1;
    built.host->processor().process(inputs, outputs, 8);
    GRAFITE_CHECK(out(0, 0) == 0);
    in.clear();
    built.host->processor().process(inputs, outputs, 8);
    for (FrameCount i = 0; i < 8; ++i)
        GRAFITE_CHECK(out(0, i) == (i == 3 ? 1 : 0));
    definition.audio_inputs.push_back({"sink", "in"});
    rejects([&] { (void)builder.build(definition, {48000, 8, 8}); });
}
} // namespace

int main()
{
    exact_feedback();
    mixed_fan_in();
    invalid_routes();
    raw_transport();
    typed_builder();
}
