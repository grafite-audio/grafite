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

#include <stdexcept>
#include <type_traits>
#include <utility>

#include "grafite/core/execution_domain.hpp"
#include "grafite/core/graph.hpp"

namespace {

using grafite::ExecutionDomain;

static_assert(!std::is_copy_constructible_v<ExecutionDomain>);
static_assert(!std::is_copy_assignable_v<ExecutionDomain>);
static_assert(std::is_nothrow_move_constructible_v<ExecutionDomain>);
static_assert(std::is_nothrow_move_assignable_v<ExecutionDomain>);

grafite::ProcessSpec make_spec()
{
    return {48000.0, 512, 128};
}

class TrackingNode final : public grafite::Node {
public:
    void process(const grafite::ProcessContext& context) noexcept override
    {
        ++calls;
        last_frames = context.frames();
        last_position = context.frame_position();
    }

    void reset() noexcept override
    {
        ++resets;
    }

    unsigned calls = 0;
    unsigned resets = 0;
    grafite::FrameCount last_frames = 0;
    grafite::FrameIndex last_position = 0;
};

class StereoGainNode final : public grafite::Node {
public:
    StereoGainNode()
        : input_(add_audio_input(2)),
          output_(add_audio_output(2))
    {
    }

    void process(const grafite::ProcessContext& context) noexcept override
    {
        const auto input = context.audio_input(input_);
        auto output = context.audio_output(output_);
        for (grafite::ChannelCount ch = 0; ch < 2; ++ch) {
            for (grafite::FrameCount i = 0; i < context.frames(); ++i) {
                output(ch, i) = 0.5F * input(ch, i);
            }
        }
    }

private:
    grafite::AudioInputIndex input_;
    grafite::AudioOutputIndex output_;
};

void test_timeline_and_reset()
{
    grafite::Graph graph;
    auto& first = graph.add_node<TrackingNode>();
    auto& second = graph.add_node<TrackingNode>();
    ExecutionDomain domain(std::move(graph).compile(make_spec()));

    GRAFITE_CHECK(domain.graph().node_count() == 2);
    GRAFITE_CHECK(domain.spec().sample_rate == 48000.0);
    GRAFITE_CHECK(domain.spec().max_block_size == 512);
    GRAFITE_CHECK(domain.spec().max_events_per_port == 128);
    GRAFITE_CHECK(domain.frame_position() == 0);

    domain.process(128);
    domain.process(64);
    domain.process(0);

    GRAFITE_CHECK(domain.frame_position() == 192);
    for (const auto* node : {&first, &second}) {
        GRAFITE_CHECK(node->calls == 2);
        GRAFITE_CHECK(node->last_frames == 64);
        GRAFITE_CHECK(node->last_position == 128);
    }

    domain.reset();
    GRAFITE_CHECK(domain.frame_position() == 0);
    GRAFITE_CHECK(first.resets == 1);
    GRAFITE_CHECK(second.resets == 1);

    domain.process(512);
    GRAFITE_CHECK(domain.frame_position() == 512);
    GRAFITE_CHECK(first.last_position == 0);
    GRAFITE_CHECK(second.last_position == 0);
    GRAFITE_CHECK(first.calls == 3);
    GRAFITE_CHECK(second.calls == 3);
}

void test_empty_graph()
{
    grafite::Graph graph;
    ExecutionDomain domain(std::move(graph).compile(make_spec()));
    GRAFITE_CHECK(domain.graph().node_count() == 0);

    domain.clear_audio_inputs(0);
    domain.process(0);
    GRAFITE_CHECK(domain.frame_position() == 0);
    domain.clear_audio_inputs(1);
    domain.process(1);
    domain.process(512);
    GRAFITE_CHECK(domain.frame_position() == 513);
    domain.reset();
    GRAFITE_CHECK(domain.frame_position() == 0);
}

void test_audio_io_and_lifetime()
{
    grafite::Graph graph;
    const auto input_id = graph.add_audio_input("Input", 2);
    const auto output_id = graph.add_audio_output("Output", 2);
    const auto silent_id = graph.add_audio_output("Silent", 1);
    auto& gain = graph.add_node<StereoGainNode>();
    graph.connect(input_id, gain, grafite::AudioInputIndex{0});
    graph.connect(gain, grafite::AudioOutputIndex{0}, output_id);

    ExecutionDomain domain(std::move(graph).compile(make_spec()));
    auto input = domain.audio_input_buffer(input_id);
    const auto output = domain.audio_output_buffer(output_id);
    const auto silent = domain.audio_output_buffer(silent_id);

    GRAFITE_CHECK(input.channels() == 2 && input.frames() == 512);
    GRAFITE_CHECK(output.channels() == 2 && output.frames() == 512);
    GRAFITE_CHECK(silent.channels() == 1 && silent.frames() == 512);

    domain.clear_audio_inputs(128);
    input(0, 0) = 0.5F;
    input(1, 127) = -1.0F;
    domain.process(128);
    GRAFITE_CHECK(output(0, 0) == 0.25F);
    GRAFITE_CHECK(output(1, 127) == -0.5F);
    GRAFITE_CHECK(output(0, 1) == 0.0F);
    for (grafite::FrameCount i = 0; i < 128; ++i) {
        GRAFITE_CHECK(silent(0, i) == 0.0F);
    }

    input(0, 0) = -0.75F;
    domain.clear_audio_inputs(0);
    domain.process(0);
    GRAFITE_CHECK(domain.frame_position() == 128);
    GRAFITE_CHECK(input(0, 0) == -0.75F);
    GRAFITE_CHECK(output(0, 0) == 0.25F);

    ExecutionDomain moved(std::move(domain));
    GRAFITE_CHECK(moved.frame_position() == 128);
    GRAFITE_CHECK(moved.audio_input_buffer(input_id).channel(0) ==
           input.channel(0));
    GRAFITE_CHECK(moved.audio_output_buffer(output_id).channel(0) ==
           output.channel(0));
    GRAFITE_CHECK(moved.audio_output_buffer(silent_id).channel(0) ==
           silent.channel(0));

    moved.clear_audio_inputs(64);
    input(1, 1) = 0.5F;
    moved.process(64);
    GRAFITE_CHECK(moved.frame_position() == 192);
    GRAFITE_CHECK(output(0, 0) == 0.0F);
    GRAFITE_CHECK(output(1, 1) == 0.25F);

    grafite::Graph empty;
    ExecutionDomain destination(std::move(empty).compile(make_spec()));
    destination = std::move(moved);
    GRAFITE_CHECK(destination.frame_position() == 192);
    GRAFITE_CHECK(destination.audio_input_buffer(input_id).channel(0) ==
           input.channel(0));
    GRAFITE_CHECK(destination.audio_output_buffer(output_id).channel(0) ==
           output.channel(0));
    GRAFITE_CHECK(destination.audio_output_buffer(silent_id).channel(0) ==
           silent.channel(0));

    destination.reset();
    GRAFITE_CHECK(destination.frame_position() == 0);
    GRAFITE_CHECK(destination.audio_input_buffer(input_id).channel(0) ==
           input.channel(0));
    GRAFITE_CHECK(destination.audio_output_buffer(output_id).channel(0) ==
           output.channel(0));
    GRAFITE_CHECK(destination.audio_output_buffer(silent_id).channel(0) ==
           silent.channel(0));
    GRAFITE_CHECK(input(1, 1) == 0.5F); // Reset does not clear external inputs.
    destination.clear_audio_inputs(32);
    input(0, 0) = -1.0F;
    destination.process(32);
    GRAFITE_CHECK(destination.frame_position() == 32);
    GRAFITE_CHECK(output(0, 0) == -0.5F);
    GRAFITE_CHECK(output(1, 1) == 0.0F);
    GRAFITE_CHECK(silent(0, 0) == 0.0F);
}

}  // namespace

int main()
{
    test_timeline_and_reset();
    test_empty_graph();
    test_audio_io_and_lifetime();
    return 0;
}
