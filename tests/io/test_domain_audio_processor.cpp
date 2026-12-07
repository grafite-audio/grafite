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
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/io/domain_audio_processor.hpp"
#include "grafite/io/audio_ring_buffer.hpp"
#include "grafite/io/ring_buffer_engine_processor.hpp"
#include "grafite/io/ring_buffer_playback_processor.hpp"
#include "multigraph_loopback_processor.hpp"
#include "output_level_processor.hpp"

namespace {

using namespace grafite;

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

void test_connected_adapter()
{
    auto fixture = examples::make_multigraph_loopback({48000.0, 8, 128});
    auto& domain = fixture.domain;
    GRAFITE_CHECK(domain.graph_count() == 4);
    io::DomainAudioProcessor adapter(
        domain, {fixture.input}, {fixture.output}
    );

    AudioBuffer source(2, 8);
    AudioBuffer destination(2, 8);
    source(0, 0) = 0.75F;
    source(1, 2) = -0.5F;
    destination(0, 7) = 0.875F;
    const std::array<ConstAudioBufferView, 1> inputs{source.view()};
    std::array<AudioBufferView, 1> outputs{destination.view()};

    adapter.process(inputs, outputs, 3);
    GRAFITE_CHECK(std::abs(destination(0, 0) - 0.015F) < 1e-7F);
    GRAFITE_CHECK(std::abs(destination(1, 2) + 0.01F) < 1e-7F);
    GRAFITE_CHECK(destination(0, 7) == 0.875F);
    GRAFITE_CHECK(domain.frame_position() == 3);

    source.clear();
    source(1, 0) = 0.25F;
    adapter.process(inputs, outputs, 1);
    GRAFITE_CHECK(destination(0, 0) == 0.0F);
    GRAFITE_CHECK(std::abs(destination(1, 0) - 0.005F) < 1e-7F);
    adapter.process(inputs, outputs, 0);
    GRAFITE_CHECK(domain.frame_position() == 4);
    GRAFITE_CHECK(std::abs(destination(1, 0) - 0.005F) < 1e-7F);

    domain.reset();
    adapter.process(inputs, outputs, 1);
    GRAFITE_CHECK(domain.frame_position() == 1);

    // Every stage has the same local input ID; the master's is routed.
    expect_invalid([&] {
        io::DomainAudioProcessor invalid(
            domain, {{{1}, fixture.input.port}}, {fixture.output}
        );
    });
    expect_invalid([&] {
        io::DomainAudioProcessor invalid(
            domain, {{{0}, fixture.input.port}}, {fixture.output}
        );
    });
    expect_invalid([&] {
        io::DomainAudioProcessor invalid(
            domain, {fixture.input, fixture.input}, {fixture.output}
        );
    });
    expect_invalid([&] {
        io::DomainAudioProcessor invalid(
            domain, {fixture.input}, {{{5}, fixture.output.port}}
        );
    });

    io::DomainAudioProcessor silent(domain, {}, {fixture.output});
    silent.process({}, outputs, 1);
    GRAFITE_CHECK(destination(0, 0) == 0.0F);
    GRAFITE_CHECK(destination(1, 0) == 0.0F);
}

void test_configured_gain_and_output_level()
{
    auto fixture = examples::make_multigraph_loopback(
        {48000.0, 4, 128}, 0.5F
    );
    io::DomainAudioProcessor adapter(
        fixture.domain, {fixture.input}, {fixture.output}
    );
    examples::OutputLevelProcessor measured(adapter);
    AudioBuffer source(2, 4);
    AudioBuffer destination(2, 4);
    source(0, 0) = 0.5F;
    source(1, 0) = -0.5F;
    destination(0, 3) = 9.0F;
    const std::array<ConstAudioBufferView, 1> inputs{source.view()};
    std::array<AudioBufferView, 1> outputs{destination.view()};

    measured.process(inputs, outputs, 1);
    GRAFITE_CHECK(destination(0, 0) == 0.25F);
    GRAFITE_CHECK(destination(1, 0) == -0.25F);
    GRAFITE_CHECK(destination(0, 3) == 9.0F);
    GRAFITE_CHECK(measured.samples() == 2);
    GRAFITE_CHECK(measured.rms() == 0.25);
    GRAFITE_CHECK(measured.peak() == 0.25);
    GRAFITE_CHECK(measured.nonfinite() == 0);

    measured.process(inputs, outputs, 0);
    GRAFITE_CHECK(measured.samples() == 2);
    GRAFITE_CHECK(fixture.domain.frame_position() == 1);

    source.clear();
    measured.process(inputs, outputs, 2);
    GRAFITE_CHECK(measured.samples() == 6);
    GRAFITE_CHECK(std::abs(measured.rms() - std::sqrt(0.125 / 6.0)) < 1e-12);
    GRAFITE_CHECK(measured.peak() == 0.25);
    GRAFITE_CHECK(fixture.domain.frame_position() == 3);
}

void test_qualified_bus_order()
{
    Graph a;
    Graph b;
    const auto in_a = a.add_audio_input("In", 1);
    const auto out_a = a.add_audio_output("Out", 1);
    const auto in_b = b.add_audio_input("In", 1);
    const auto out_b = b.add_audio_output("Out", 1);
    auto& gain_a = a.add_node<examples::GainNode>(1, 0.5F);
    auto& gain_b = b.add_node<examples::GainNode>(1, 2.0F);
    a.connect(in_a, gain_a, AudioInputIndex{0});
    a.connect(gain_a, AudioOutputIndex{0}, out_a);
    b.connect(in_b, gain_b, AudioInputIndex{0});
    b.connect(gain_b, AudioOutputIndex{0}, out_b);

    const ProcessSpec spec{48000.0, 4, 128};
    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(b).compile(spec));
    ExecutionDomain domain(
        std::move(a).compile(spec), std::move(additional)
    );
    // Same local IDs, reverse input order, repeated output binding.
    io::DomainAudioProcessor adapter(
        domain, {{{2}, in_b}, {{1}, in_a}},
        {{{1}, out_a}, {{2}, out_b}, {{1}, out_a}}
    );
    AudioBuffer first(1, 4);
    AudioBuffer second(1, 4);
    AudioBuffer output_a(1, 4);
    AudioBuffer output_b(1, 4);
    AudioBuffer repeated(1, 4);
    first(0, 0) = 0.25F;
    second(0, 0) = 0.75F;
    const std::array<ConstAudioBufferView, 2> inputs{
        first.view(), second.view()
    };
    std::array<AudioBufferView, 3> outputs{
        output_a.view(), output_b.view(), repeated.view()
    };
    adapter.process(inputs, outputs, 1);
    GRAFITE_CHECK(output_a(0, 0) == 0.375F);
    GRAFITE_CHECK(output_b(0, 0) == 0.5F);
    GRAFITE_CHECK(repeated(0, 0) == 0.375F);
    GRAFITE_CHECK(domain.frame_position() == 1);
}

void test_fifo_to_connected_domain()
{
    io::AudioRingBuffer ring(1, 16);
    AudioBuffer samples(1, 8);
    for (FrameCount i = 0; i < 8; ++i) {
        samples(0, i) = static_cast<Sample>(i + 1);
    }
    GRAFITE_CHECK(ring.write(samples.view(), 8) == 8);
    io::RingBufferPlaybackProcessor source(
        ring, 48000.0, 48000.0, 2, 1.0F
    );
    auto fixture = examples::make_multigraph_loopback({48000.0, 4, 128});
    io::DomainAudioProcessor dsp(
        fixture.domain, {fixture.input}, {fixture.output}
    );
    io::RingBufferEngineProcessor processor(source, dsp, 4);
    AudioBuffer output(2, 4);
    std::array<AudioBufferView, 1> outputs{output.view()};
    processor.process({}, outputs, 4);
    for (FrameCount i = 0; i < 4; ++i) {
        const auto expected = 0.02F * static_cast<Sample>(i + 1);
        GRAFITE_CHECK(std::abs(output(0, i) - expected) < 1e-6F);
        GRAFITE_CHECK(std::abs(output(1, i) - expected) < 1e-6F);
    }
    GRAFITE_CHECK(fixture.domain.frame_position() == 4);
    GRAFITE_CHECK(source.underflow_events() == 0);
}

}  // namespace

int main()
{
    test_connected_adapter();
    test_configured_gain_and_output_level();
    test_qualified_bus_order();
    test_fifo_to_connected_domain();
    return 0;
}
