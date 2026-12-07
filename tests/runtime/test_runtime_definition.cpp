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

#include "../support/check.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

#include "grafite/dsp/builtin_modules.hpp"
#include "grafite/event/parameter_event.hpp"
#include "grafite/runtime/runtime_definition.hpp"

namespace {
using namespace grafite;
using namespace grafite::runtime;

constexpr ProcessSpec spec{48000, 8, 8};

template <typename F>
void rejects(F&& operation)
{
    try {
        operation();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error("Expected invalid runtime definition");
}

GraphDefinition gain(double initial, std::int64_t channels = 1)
{
    GraphDefinition d;
    d.nodes = {{"gain", "grafite.gain", {
        {"channels", channels}, {"initial_gain", initial}}}};
    d.audio_inputs = {{"in", static_cast<ChannelCount>(channels)}};
    d.audio_outputs = {{"out", static_cast<ChannelCount>(channels)}};
    d.event_inputs = {"control"};
    d.audio_input_connections = {{"in", {"gain", {0}}}};
    d.audio_output_connections = {{{"gain", {0}}, "out"}};
    d.event_input_connections = {{"control", {"gain", {0}}}};
    d.parameters = {{"control", {"gain", {0}}, {1}}};
    return d;
}

GraphDefinition constant()
{
    GraphDefinition d;
    d.nodes = {{"source", "grafite.control_math", {{"bias", 0.25}}}};
    d.audio_outputs = {{"out", 1}};
    d.audio_output_connections = {{{"source", {0}}, "out"}};
    return d;
}

RuntimeDefinition definition()
{
    RuntimeDefinition d;
    // Primary graph is the sink, intentionally not the first to execute.
    d.domain.graphs = {{"mix", gain(0.5)}, {"input", gain(0.5)},
                       {"generator", constant()}, {"monitor", gain(1.0)}};
    d.domain.audio_connections = {
        {{"input", "out"}, {"mix", "in"}},
        {{"generator", "out"}, {"mix", "in"}},
        {{"input", "out"}, {"monitor", "in"}}
    };
    d.audio_inputs = {{"input", "in"}};
    d.audio_outputs = {{"monitor", "out"}, {"mix", "out"}};
    d.event_inputs = {{"input_gain", {"input", "control"}, 8},
                      {"mix_gain", {"mix", "control"}, 8}};
    return d;
}

/// Offline driver implementing the ordinary RuntimeSession contract.
class Driver {
public:
    explicit Driver(io::AudioProcessor& processor) : processor_(processor) {}
    void start() { active_ = true; }
    void stop() { active_ = false; }

    void render(FrameCount frames)
    {
        GRAFITE_CHECK_MSG(active_, "Driver not running");
        const std::array<ConstAudioBufferView, 1> in{input.view()};
        std::array<AudioBufferView, 2> out{monitor.view(), mix.view()};
        processor_.process(in, out, frames);
    }

    AudioBuffer input{1, 8}, monitor{1, 8}, mix{1, 8};

private:
    io::AudioProcessor& processor_;
    bool active_ = false;
};

void test_domain(const ModuleRegistry& registry)
{
    const DomainBuilder builder(registry);
    const auto recipe = definition();
    auto built = builder.build(recipe.domain, spec);
    GRAFITE_CHECK_MSG(built.domain.graph_count() == 4 &&
          built.bindings.graph("mix").id.value == 1 &&
          built.bindings.graph("generator").id.value == 3,
          "Graph IDs follow registration order");
    const auto input = built.bindings.audio_input({"input", "in"});
    const auto mix = built.bindings.audio_output({"mix", "out"});
    auto view = built.domain.qualified_audio_input_buffer(input);
    for (FrameCount i = 0; i < 8; ++i) view(0, i) = 1;
    built.domain.process(8);
    const auto out = built.domain.qualified_audio_output_buffer(mix);
    for (FrameCount i = 0; i < 8; ++i) {
        GRAFITE_CHECK_MSG(out(0, i) == 0.375F, "Same-block domain fan-in");
    }
    rejects([&] { (void)built.bindings.audio_output({"mix", "in"}); });
    rejects([&] { (void)built.bindings.event_output({"mix", "control"}); });
    rejects([&] { (void)built.domain.qualified_audio_input_buffer(
        built.bindings.audio_input({"mix", "in"})); });
}

void test_runtime(const ModuleRegistry& registry)
{
    const RuntimeBuilder builder(registry);
    const auto recipe = definition();
    auto a = builder.build(recipe, spec);
    auto b = builder.build(recipe, spec);
    auto* queue = a.event_queues.at("input_gain");
    GRAFITE_CHECK_MSG(queue != b.event_queues.at("input_gain") &&
          queue->capacity() == 8 && a.host->graph_count() == 4,
          "Independent hosts and queues");
    GRAFITE_CHECK_MSG(queue->submit(3, event::ParameterEvent::make(0, {1}, 1.0)) ==
          event::SubmitResult::accepted, "Input gain event");
    GRAFITE_CHECK_MSG(a.event_queues.at("mix_gain")->submit(
          5, event::ParameterEvent::make(0, {1}, 0.25)) ==
          event::SubmitResult::accepted, "Mixer gain event");

    RuntimeSession<Driver> sa(*a.host,
        std::make_unique<Driver>(a.host->processor()));
    RuntimeSession<Driver> sb(*b.host,
        std::make_unique<Driver>(b.host->processor()));
    sa.start();
    sb.start();
    for (FrameCount i = 0; i < 8; ++i) {
        sa.driver().input(0, i) = 1;
        sb.driver().input(0, i) = 1;
    }
    sa.driver().render(0);
    GRAFITE_CHECK_MSG(!a.host->clock().snapshot(), "Zero block leaves clock untouched");
    sa.driver().render(8);
    sb.driver().render(8);
    for (FrameCount i = 0; i < 8; ++i) {
        const float source = i < 3 ? 0.5F : 1.0F;
        const float mixer = i < 5 ? 0.5F : 0.25F;
        GRAFITE_CHECK_MSG(sa.driver().monitor(0, i) == source &&
              sa.driver().mix(0, i) == (source + 0.25F) * mixer,
              "Bus order, fan-out/fan-in and qualified event timing");
        GRAFITE_CHECK_MSG(sb.driver().monitor(0, i) == 0.5F &&
              sb.driver().mix(0, i) == 0.375F,
              "Independent runtime state");
    }
    sa.stop();
    sb.stop();
    GRAFITE_CHECK_MSG(a.host->stopped_frame_position() == 8 &&
          queue->stats().delivered == 1 &&
          a.event_queues.at("mix_gain")->stats().delivered == 1 &&
          b.event_queues.at("input_gain")->stats().delivered == 0,
          "Independent event delivery and timeline");
    a.host->reset();
    GRAFITE_CHECK_MSG(a.host->stopped_frame_position() == 0 &&
          queue->stats().delivered == 0, "Runtime reset");

    // A one-graph domain, no physical input and no ingress bindings.
    RuntimeDefinition single;
    single.domain.graphs = {{"generator", constant()}};
    single.audio_outputs = {{"generator", "out"}};
    auto mono = builder.build(single, spec);
    AudioBuffer output(1, 8);
    std::array<AudioBufferView, 1> outputs{output.view()};
    mono.host->processor().process({}, outputs, 8);
    GRAFITE_CHECK_MSG(output(0, 0) == 0.25F && output(0, 7) == 0.25F,
          "Single graph generator");
}

void test_invalid(const ModuleRegistry& registry)
{
    const RuntimeBuilder builder(registry);
    const auto good = definition();
    auto d = good;
    d.domain.graphs.clear();
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.domain.graphs[0].name.clear();
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.domain.graphs.push_back(d.domain.graphs.front());
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.domain.audio_connections[0].source.graph = "missing";
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.domain.audio_connections[0].source.port = "in";
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.domain.audio_connections[0].destination.port = "out";
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.domain.graphs[0].definition = gain(0.5, 2);
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.domain.audio_connections.push_back(d.domain.audio_connections.front());
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.domain.audio_connections.push_back({{"mix", "out"}, {"input", "in"}});
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.domain.audio_connections.push_back({{"mix", "out"}, {"mix", "in"}});
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.audio_inputs.push_back({"mix", "in"});
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.audio_inputs.push_back(d.audio_inputs.front());
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.audio_outputs[0].port = "missing";
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.event_inputs[0].capacity = 0;
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.event_inputs.push_back(d.event_inputs.front());
    rejects([&] { (void)builder.build(d, spec); });
    d.event_inputs.back().name = "alias";
    rejects([&] { (void)builder.build(d, spec); });
    d = good;
    d.event_inputs[0].input.port = "missing";
    rejects([&] { (void)builder.build(d, spec); });

    // Repeated output binding is allowed by the existing bus adapter.
    d = good;
    d.audio_outputs.push_back(d.audio_outputs.front());
    auto valid = builder.build(d, spec);
    GRAFITE_CHECK_MSG(valid.host->graph_count() == 4, "Build after errors");
}

}  // namespace

int main()
{
    try {
        ModuleRegistry registry;
        dsp::register_builtin_modules(registry);
        test_domain(registry);
        test_runtime(registry);
        test_invalid(registry);
        std::cout << "Runtime definition PASS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
