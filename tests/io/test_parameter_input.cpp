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
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include "grafite/control/midi_cc_map.hpp"
#include "grafite/dsp/adsr.hpp"
#include "grafite/dsp/polyphonic_voice.hpp"
#include "grafite/io/event_ingress.hpp"
#include "grafite/io/parameter_input.hpp"

using namespace grafite;
using namespace grafite::dsp;
using namespace grafite::io;
using namespace grafite::event;

namespace {

void near(double actual, double expected)
{
    GRAFITE_CHECK(std::isfinite(actual) && std::abs(actual - expected) < 1e-6);
}

template <typename F>
void reject(F f)
{
    bool rejected = false;
    try { f(); } catch (const std::invalid_argument&) { rejected = true; }
    GRAFITE_CHECK(rejected);
}

constexpr ParameterId gain{1}, cutoff{10};
const std::array<ParameterDescriptor, 2> schema{{
    {gain, "gain", "Gain", "ratio", 0, 1, 0.1},
    {cutoff, "cutoff", "Cutoff", "Hz", 20, 20000, 1000}
}};

void test_mapping()
{
    MidiCcMap map;
    map.bind({7, gain, 0, 1}, schema);
    map.bind({74, cutoff, 20, 20000, ControlScale::logarithmic}, schema);
    const auto value = [&](unsigned cc, unsigned v, ParameterId id) {
        const auto e = map.translate(12, cc, v);
        GRAFITE_CHECK(e && e->frame_offset() == 12);
        const auto change = ParameterEvent::decode(*e);
        GRAFITE_CHECK(change && change->id == id && !change->initialize);
        return change->value;
    };
    near(value(7, 0, gain), 0);
    near(value(7, 64, gain), 64.0 / 127);
    near(value(7, 127, gain), 1);
    near(value(74, 0, cutoff), 20);
    near(value(74, 127, cutoff), 20000);
    near(value(74, 64, cutoff), 20 * std::pow(1000, 64.0 / 127));
    GRAFITE_CHECK(!map.translate(0, 8, 64));
    GRAFITE_CHECK(!map.translate(0, 7, 128));
    GRAFITE_CHECK(!map.translate(0, 128, 1));
    for (unsigned cc : {0, 1, 6, 32, 38, 64, 96, 99, 100, 120, 121, 123, 127, 128})
        reject([&] { map.bind({cc, gain, 0, 1}, schema); });
    reject([&] { map.bind({7, gain, 0, 1}, schema); });
    reject([&] { map.bind({8, {99}, 0, 1}, schema); });
    reject([&] { map.bind({8, gain, 0, 2}, schema); });
    reject([&] { map.bind({8, gain, 1, 0}, schema); });
    reject([&] { map.bind({8, gain, 0, 1, ControlScale::logarithmic}, schema); });
}

void test_discrete_input()
{
    using Result = ParameterSubmitResult;
    const std::array<ParameterDescriptor, 1> modes{{
        {{3}, "mode", "Mode", "", 0, 5, 0, {{0, "off"}, {5, "on"}}}
    }};
    MidiCcMap map;
    reject([&] { map.bind({7, {3}, 0, 5}, modes); });
    ProcessingClock clock(1000);
    ScheduledEventQueue queue(2);
    ParameterInput input(modes, clock, queue, 10);
    GRAFITE_CHECK(input.submit_frame(10, {3}, 1) == Result::out_of_range);
    GRAFITE_CHECK(input.submit_frame(10, {3}, 2.5) == Result::out_of_range);
    GRAFITE_CHECK(input.submit_frame(10, {3}, 5) == Result::accepted);
    GRAFITE_CHECK(input.submit_frame(11, {3}, 0) == Result::accepted);
    EventBuffer dest(2);
    queue.drain(10, 2, dest.view());
    GRAFITE_CHECK(dest.size() == 2);
    GRAFITE_CHECK(ParameterEvent::decode(dest[0])->value == 5);
    GRAFITE_CHECK(ParameterEvent::decode(dest[1])->value == 0);
}

void test_input()
{
    using Result = ParameterSubmitResult;
    ProcessingClock clock(1000);
    ScheduledEventQueue queue(2);
    ParameterInput input(schema, clock, queue, 10);
    GRAFITE_CHECK(input.submit(0, gain, 0.5) == Result::clock_unavailable);
    GRAFITE_CHECK(input.submit_frame(110, {99}, 0.5) == Result::unknown_id);
    GRAFITE_CHECK(input.submit_frame(110, gain, 2) == Result::out_of_range);
    GRAFITE_CHECK(input.submit_frame(110, gain,
        std::numeric_limits<double>::quiet_NaN()) == Result::out_of_range);
    clock.publish(1000000000, 100);
    GRAFITE_CHECK(input.submit(1000000000, gain, 0.2) == Result::accepted);
    GRAFITE_CHECK(input.submit(3000000000, gain, 0.3) == Result::timestamp_out_of_range);
    clock.publish(1001000000, 80);
    GRAFITE_CHECK(input.submit(1001000000, gain, 0.4) == Result::out_of_order);
    FrameIndex correction = 0;
    GRAFITE_CHECK(input.submit_arrival(1001000000, gain, 0.4, correction) ==
            Result::accepted && correction == 20);
    GRAFITE_CHECK(input.submit_frame(111, gain, 0.5) == Result::full);
    EventBuffer dest(4);
    queue.drain(100, 16, dest.view());
    GRAFITE_CHECK(dest.size() == 2 && queue.stats().delivered == 2);
    GRAFITE_CHECK(dest[0].frame_offset() == 10 && dest[1].frame_offset() == 10);
    near(ParameterEvent::decode(dest[0])->value, 0.2);
    near(ParameterEvent::decode(dest[1])->value, 0.4);
    GRAFITE_CHECK(input.submit_frame(111, gain, 0.5) == Result::accepted);
    queue.drain(116, 1, dest.view());
    GRAFITE_CHECK(queue.stats().late == 1 && dest[0].frame_offset() == 0);
}

void voice(Graph& g, const VoiceGraphPorts& ports)
{
    auto& env = g.add_node<AdsrNode>(AdsrSpec{0, 0, 1, 0.004});
    g.connect(ports.gate, env, AudioInputIndex{0});
    g.connect(env, AudioOutputIndex{0}, ports.audio);
    g.connect(env, AudioOutputIndex{1}, ports.complete);
}

std::vector<Sample> render(FrameCount block)
{
    Graph g;
    auto midi = g.add_event_input("MIDI");
    auto control = g.add_event_input("Application");
    auto out = g.add_audio_output("Audio", 1);
    auto& poly = g.add_node<PolyphonicVoiceNode>(voice, 1, 1, 0, 0.1);
    poly.bind_midi_cc({7, gain, 0, 1});
    poly.enable_state_publication();
    g.connect(midi, poly, PolyphonicVoiceNode::midi_input);
    g.connect(control, poly, PolyphonicVoiceNode::parameter_input);
    g.connect(poly, AudioOutputIndex{0}, out);
    Engine engine(std::move(g).compile({1000, 16, 16}));
    ProcessingClock clock(1000);
    EventIngress ingress(engine);
    ingress.attach_clock(clock);
    auto& m = ingress.add_input(midi, 32);
    auto& c = ingress.add_input(control, 32);
    ParameterInput app(poly.parameter_descriptors(
        PolyphonicVoiceNode::parameter_input), clock, c, 0);
    const auto send = [&](FrameIndex frame, unsigned status, unsigned a,
                          unsigned b) {
        GRAFITE_CHECK(m.submit(frame, MidiEvent::make(0, status, a, b)) ==
                SubmitResult::accepted);
    };
    send(0, 0x90, 60, 127);
    send(1, 0xb0, 7, 127);
    send(2, 0xb0, 7, 0);
    GRAFITE_CHECK(app.submit_frame(2, gain, 0.25) == ParameterSubmitResult::accepted);
    send(3, 0xb1, 7, 127); // other channel
    send(4, 0xb0, 1, 127); // unmapped musical controller
    send(5, 0xb0, 64, 127);
    send(6, 0x80, 60, 0);
    send(7, 0xb0, 121, 0); // preserve patch
    send(9, 0xb0, 120, 0);
    send(10, 0x90, 62, 127);
    send(11, 0xb0, 120, 0);
    std::vector<Sample> result;
    const auto output = engine.audio_output_buffer(out);
    for (FrameCount pos = 0; pos < 12;) {
        const auto n = std::min(block, 12 - pos);
        ingress.prepare_block(n, static_cast<HostTime>(pos) * 1000000);
        engine.process(n);
        for (FrameCount j = 0; j < n; ++j) result.push_back(output(0,j));
        pos += n;
    }
    const auto* snapshot = poly.read_state();
    GRAFITE_CHECK(snapshot && snapshot->mapped_cc == 2 &&
            snapshot->parameters[0].target == 0.25 && !snapshot->sustain);
    GRAFITE_CHECK(c.stats().delivered == 1 && !c.stats().late && !c.stats().dropped);
    engine.reset();
    ingress.reset();
    GRAFITE_CHECK(poly.read_state()->mapped_cc == 0);
    near(poly.read_state()->parameters[0].target, 0.1);
    return result;
}

}  // namespace

int main()
{
    test_mapping();
    test_input();
    test_discrete_input();
    const auto a = render(16);
    near(a[0], 0.1);
    near(a[1], 1);
    for (unsigned i = 2; i <= 6; ++i) near(a[i], 0.25);
    near(a[7], 0.1875);
    near(a[9], 0);
    near(a[10], 0.25);
    near(a[11], 0);
    GRAFITE_CHECK(a == render(3));
    GRAFITE_CHECK(a == render(1));
}
