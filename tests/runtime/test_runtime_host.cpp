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
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/core/graph.hpp"
#include "grafite/dsp/gain.hpp"
#include "grafite/event/parameter_event.hpp"
#include "grafite/runtime/runtime_host.hpp"

using namespace grafite;
using namespace grafite::runtime;

namespace {

template <typename Exception, typename F>
void reject(F f)
{
    bool rejected = false;
    try { f(); } catch (const Exception&) { rejected = true; }
    GRAFITE_CHECK(rejected);
}

struct GainGraph {
    Graph graph;
    GraphAudioInputId input;
    GraphAudioOutputId output;
    GraphEventInputId control;
    NodeId gain_id;

    GainGraph(ChannelCount channels, double initial)
        : input(graph.add_audio_input("In", channels)),
          output(graph.add_audio_output("Out", channels)),
          control(graph.add_event_input("Gain"))
    {
        auto& gain = graph.add_node<dsp::GainNode>(channels, initial);
        gain_id = gain.id();
        graph.connect(input, gain, AudioInputIndex{0});
        graph.connect(gain, AudioOutputIndex{0}, output);
        graph.connect(control, gain, EventInputIndex{0});
    }
};

// Deterministic driver with injectable start/stop failures. Uses the same
// processor interface as native drivers; no hardware or wall clock needed
// for the sample-value checks. Destructor simulates synchronous quiescence.
struct DriverStatus {
    bool active = false;
    unsigned destroyed = 0, waits = 0, stops = 0;
};

class Driver {
public:
    Driver(io::AudioProcessor& processor, DriverStatus& status,
           bool fail_start = false, bool fail_stop = false)
        : processor_(processor), status_(status),
          fail_start_(fail_start), fail_stop_(fail_stop)
    {}

    ~Driver()
    {
        status_.active = false;
        ++status_.destroyed;
    }

    void start()
    {
        status_.active = true;
        if (fail_start_) throw std::runtime_error("Injected start failure");
    }

    void stop()
    {
        ++status_.stops;
        if (fail_stop_) throw std::runtime_error("Injected stop failure");
        status_.active = false;
    }

    void wait()
    {
        ++status_.waits;
        status_.active = false;
    }

    void render(FrameCount frames)
    {
        GRAFITE_CHECK(status_.active);
        const std::array<ConstAudioBufferView, 2> inputs{
            mono.view(), stereo.view()
        };
        std::array<AudioBufferView, 2> outputs{
            stereo_out.view(), mono_out.view()
        };
        processor_.process(inputs, outputs, frames);
    }

    AudioBuffer mono{1, 8}, stereo{2, 8};
    AudioBuffer stereo_out{2, 8}, mono_out{1, 8};

private:
    io::AudioProcessor& processor_;
    DriverStatus& status_;
    bool fail_start_, fail_stop_;
};

// A provider can report an invalid target even if admission is correct.
class DiscreteTargetProbe final : public Node {
public:
    explicit DiscreteTargetProbe(const double& value) : value_(value)
    {
        (void)add_event_input();
    }

    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index) const noexcept override
    {
        if (index.value == 0) return schema_;
        return {};
    }

    std::optional<double> parameter_target(
        EventInputIndex index, ParameterId id) const noexcept override
    {
        return index.value == 0 && id.value == 1 ?
            std::optional<double>{value_} : std::nullopt;
    }

    void process(const ProcessContext&) noexcept override {}

private:
    const double& value_; // quiescent test-only source
    const std::array<ParameterDescriptor, 1> schema_{{
        {{1}, "mode", "Mode", "", -2, 5, 0,
         {{-2, "negative"}, {0, "off"}, {5, "high"}}}
    }};
};

void test_discrete_target()
{
    double value = 0;
    Graph graph;
    auto input = graph.add_event_input("Mode");
    auto& probe = graph.add_node<DiscreteTargetProbe>(value);
    const auto id = probe.id();
    graph.connect(input, probe, EventInputIndex{0});
    RuntimeHost host(ExecutionDomain(std::move(graph).compile({48000, 8, 8})),
                     {}, {});
    const auto target = host.bind_parameter_target({1}, id, EventInputIndex{0},
                                                    ParameterId{1});
    GRAFITE_CHECK(target.read() == 0);
    value = 5;
    GRAFITE_CHECK(target.read() == 5);
    value = -2;
    GRAFITE_CHECK(target.read() == -2);
    value = 1;
    GRAFITE_CHECK(!target.read());
    value = 0.5;
    GRAFITE_CHECK(!target.read());
    value = 6;
    GRAFITE_CHECK(!target.read());
}

void test_host()
{
    const ProcessSpec spec{48000, 8, 8};
    GainGraph a(1, 0.5), b(2, 0.25), c(1, 2);
    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(b.graph).compile(spec));
    additional.push_back(std::move(c.graph).compile(spec));
    const std::array<DomainAudioConnection, 1> routes{{
        {{{1}, a.output}, {{3}, c.input}}
    }};
    RuntimeHost host(ExecutionDomain(std::move(a.graph).compile(spec),
                                     std::move(additional), routes),
                     {{{1}, a.input}, {{2}, b.input}},
                     {{{2}, b.output}, {{3}, c.output}});
    GRAFITE_CHECK(host.graph_count() == 3 && host.spec().sample_rate == 48000);
    GRAFITE_CHECK(!host.clock().snapshot() && host.stopped_frame_position() == 0);
    auto& queue_a = host.add_event_input({{1}, a.control}, 8);
    auto& queue_b = host.add_event_input({{2}, b.control}, 8);
    const auto target_a = host.bind_parameter_target({1}, a.gain_id,
        EventInputIndex{0}, dsp::GainNode::gain_id);
    const auto target_b = host.bind_parameter_target({2}, b.gain_id,
        EventInputIndex{0}, dsp::GainNode::gain_id);
    GRAFITE_CHECK(target_a.read() == 0.5 && target_b.read() == 0.25);
    reject<std::invalid_argument>([&] {
        (void)host.bind_parameter_target({1}, a.gain_id, EventInputIndex{0},
                                         ParameterId{0});
    });
    const auto diagnostic = host.diagnostic_audio({{3}, c.output});
    const auto diagnostic_events = host.diagnostic_events({{1}, a.control});
    reject<std::invalid_argument>([&] {
        (void)host.add_event_input({{1}, a.control}, 8);
    });
    GRAFITE_CHECK(queue_a.submit(2, event::ParameterEvent::make(
        0, dsp::GainNode::gain_id, 0.25)) == event::SubmitResult::accepted);
    GRAFITE_CHECK(queue_b.submit(1, event::ParameterEvent::make(
        0, dsp::GainNode::gain_id, 0.5)) == event::SubmitResult::accepted);

    DriverStatus status, other;
    {
        RuntimeSession<Driver> session(host,
            std::make_unique<Driver>(host.processor(), status));
        RuntimeSession<Driver> competing(host,
            std::make_unique<Driver>(host.processor(), other));
        GRAFITE_CHECK(session.state() == SessionState::prepared);
        session.start();
        GRAFITE_CHECK(host.running() && status.active &&
                session.state() == SessionState::running);
        reject<std::logic_error>([&] { competing.start(); });
        reject<std::logic_error>([&] { host.reset(); });
        reject<std::logic_error>([&] {
            (void)host.bind_parameter_target({1}, a.gain_id,
                EventInputIndex{0}, dsp::GainNode::gain_id);
        });
        reject<std::logic_error>([&] { (void)host.stopped_frame_position(); });
        reject<std::logic_error>([&] {
            (void)host.add_event_input({{3}, c.control}, 8);
        });
        auto& driver = session.driver();
        for (FrameCount i = 0; i < 8; ++i) {
            driver.mono(0, i) = 0.5F;
            driver.stereo(0, i) = 1;
            driver.stereo(1, i) = -0.5F;
        }
        driver.render(0);
        GRAFITE_CHECK(!host.clock().snapshot());
        driver.render(4);
        const auto first = host.clock().snapshot();
        GRAFITE_CHECK(first && first->frame == 0);
        GRAFITE_CHECK(host.processing_frame_position() == 4);
        GRAFITE_CHECK(target_a.read() == 0.25 && target_b.read() == 0.5);
        GRAFITE_CHECK(driver.mono_out(0, 0) == 0.5F &&
                driver.mono_out(0, 1) == 0.5F &&
                driver.mono_out(0, 2) == 0.25F &&
                driver.mono_out(0, 3) == 0.25F);
        GRAFITE_CHECK(driver.stereo_out(0, 0) == 0.25F &&
                driver.stereo_out(0, 1) == 0.5F &&
                driver.stereo_out(1, 1) == -0.25F);
        // Diagnostics belong to the same serial owner in this fake driver.
        GRAFITE_CHECK(diagnostic(0, 2) == 0.25F);
        GRAFITE_CHECK(diagnostic_events.size() == 1 &&
                diagnostic_events[0].frame_offset() == 2);
        driver.render(2);
        GRAFITE_CHECK(host.clock().snapshot()->frame == 4);
        GRAFITE_CHECK(driver.mono_out(0, 0) == 0.25F);
        session.wait();
        session.stop(); // idempotent after success
        GRAFITE_CHECK(status.waits == 1 && status.stops == 0 &&
                !host.running() && !status.active);
        GRAFITE_CHECK(session.state() == SessionState::stopped &&
                host.stopped_frame_position() == 6);
        GRAFITE_CHECK(queue_a.stats().delivered == 1 &&
                queue_b.stats().delivered == 1);
        reject<std::logic_error>([&] { session.start(); });
        reject<std::logic_error>([&] { competing.start(); });
    }
    GRAFITE_CHECK(status.destroyed == 1 && other.destroyed == 1);
    GRAFITE_CHECK(queue_a.submit(100, event::ParameterEvent::make(
        0, dsp::GainNode::gain_id, 0)) == event::SubmitResult::accepted);
    host.reset();
    GRAFITE_CHECK(host.stopped_frame_position() == 0 && !host.clock().snapshot());
    GRAFITE_CHECK(!queue_a.stats().delivered && diagnostic_events.empty());
    GRAFITE_CHECK(queue_a.submit(1, event::ParameterEvent::make(
        0, dsp::GainNode::gain_id, 0.5)) == event::SubmitResult::accepted);
    DriverStatus restarted;
    {
        RuntimeSession<Driver> session(host,
            std::make_unique<Driver>(host.processor(), restarted));
        session.start();
        session.driver().mono(0, 0) = 0.5F;
        session.driver().stereo(0, 0) = 1;
        session.driver().render(1);
        GRAFITE_CHECK(session.driver().mono_out(0, 0) == 0.5F &&
                session.driver().stereo_out(0, 0) == 0.25F);
        // Scope exit must destroy the active driver before unlocking host.
    }
    GRAFITE_CHECK(!host.running() && !restarted.active && restarted.destroyed == 1);
    GRAFITE_CHECK(host.stopped_frame_position() == 1);
}

void test_failure()
{
    Graph graph;
    RuntimeHost host(ExecutionDomain(std::move(graph).compile({48000, 8, 8})),
                     {}, {});
    DriverStatus bad_start, bad_stop, good;
    {
        RuntimeSession<Driver> session(host,
            std::make_unique<Driver>(host.processor(), bad_start, true));
        reject<std::runtime_error>([&] { session.start(); });
        GRAFITE_CHECK(!host.running() && !bad_start.active &&
                bad_start.destroyed == 1 && session.state() == SessionState::failed);
        reject<std::logic_error>([&] { (void)session.driver(); });
    }
    host.reset();
    {
        RuntimeSession<Driver> session(host,
            std::make_unique<Driver>(host.processor(), bad_stop, false, true));
        session.start();
        reject<std::runtime_error>([&] { session.stop(); });
        GRAFITE_CHECK(!host.running() && !bad_stop.active &&
                bad_stop.destroyed == 1 && session.state() == SessionState::failed);
    }
    host.reset();
    {
        RuntimeSession<Driver> session(host,
            std::make_unique<Driver>(host.processor(), good));
        session.start();
        session.stop();
        GRAFITE_CHECK(!host.running() && session.state() == SessionState::stopped);
        GRAFITE_CHECK(good.stops == 1 && !good.active);
    }
}

}  // namespace

int main()
{
    test_host();
    test_discrete_target();
    test_failure();
}
